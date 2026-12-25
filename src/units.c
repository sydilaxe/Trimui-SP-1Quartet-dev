/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See units.h. */
#include "units.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

Unit unit[NU];

enum { ASKING, IS_UNIT, IS_SPARE, IS_OTHER };
typedef struct {
    char name[48];
    int kind, slot, tries;
    uint32_t next;
    uint8_t st, d[2], sx[16];
    int nd, sxn;                  /* sxn -1: not in a SysEx */
} Port;
static Port port[MAXPORT];
static int nport;
static UnitsIo io;
static uint32_t now_ms, last_tick, here_next;

void units_init(const UnitsIo *i)
{
    int u;
    io = *i;
    nport = 0;
    last_tick = here_next = now_ms = 0;
    memset(unit, 0, sizeof unit);
    for (u = 0; u < NU; u++)
        unit[u].port = -1;
}

int units_here(int u) { return u >= 0 && u < NU && unit[u].port >= 0; }
int units_count(void)
{
    int u, n = 0;
    for (u = 0; u < NU; u++)
        n += units_here(u);
    return n;
}
int units_spare(void)
{
    int k, n = 0;
    for (k = 0; k < nport; k++)
        n += port[k].kind == IS_SPARE;
    return n;
}
int units_get(int u, int bank, int cc) { return units_here(u) ? unit[u].val[bank][cc] : -1; }

static void sysex(int k, int what)
{
    uint8_t m[5] = {0xF0, 0x7D, 0x51, (uint8_t)what, 0xF7};
    io.send(k, m, 5);
}
static void cc_out(int u, int ch, int cc, int v)
{
    uint8_t m[3] = {(uint8_t)(0xB0 | ch), (uint8_t)cc, (uint8_t)v};
    io.send(unit[u].port, m, 3);
}

int units_newer(int cc) { return cc == CC_FILTER || cc == CC_GLIDE || cc == CC_DETUNE || (cc >= CC_SUSTAIN && cc <= CC_GOING) || cc == CC_SELF || cc == CC_RANGE || cc >= CC_LENGTH; }
void (*units_hand)(int u, int bank, int cc);
void units_set(int u, int bank, int cc, int v)
{
    if (!units_here(u) || v < 0 || v > 127 || unit[u].val[bank][cc] == v || (units_newer(cc) && unit[u].val[bank][cc] < 0))
        return;
    unit[u].val[bank][cc] = (int16_t)v;
    if (!bank && cc == CC_CHORD)  /* (a chord takes the voices' own notes back) */
        for (int k = 1; k < BANKS; k++)
            unit[u].val[k][CC_NOTE] = 0;
    unit[u].asked = now_ms;
    cc_out(u, bank ? 9 + bank : 0, cc, v);
    if (units_hand)
        units_hand(u, bank, cc);
}

void units_lean(int u, int bank, int cc, float by)
{
    int was, is, fine = (cc >= CC_MORPH && cc <= CC_GATE) || (cc >= CC_FOLD && cc <= CC_HIGHCUT), ch = bank ? 5 + bank : 14;
    const int F = fine ? 8192 : 64;
    if (!units_here(u))
        return;
    by = by < -1.0f ? -1.0f : by > 1.0f ? 1.0f : by;
    was = (int)lroundf(unit[u].lean[bank][cc] * F);
    is = (int)lroundf(by * F);
    if (is > F - 1)
        is = F - 1;
    if (is == was)
        return;
    unit[u].lean[bank][cc] = (float)is / F;
    is += F;
    if (!fine) {
        cc_out(u, ch, cc, is);
        return;
    }
    cc_out(u, ch, cc, is >> 7);
    if (is & 127)                 /* (the coarse half alone takes the fine as 0) */
        cc_out(u, ch, cc + 32, is & 127);
}

void units_note(int u, int v, int note, int vel)
{
    uint8_t m[3] = {(uint8_t)((vel ? 0x9A : 0x8A) + v), (uint8_t)note, (uint8_t)vel};
    if (!units_here(u))
        return;
    if (vel)
        unit[u].val[v + 1][CC_NOTE] = (int16_t)note;
    unit[u].val[0][CC_ON + v] = vel ? 127 : 0;
    unit[u].asked = now_ms;
    io.send(unit[u].port, m, 3);
}

void units_key(int u, int note, int vel)
{
    uint8_t m[3] = {vel ? 0x90 : 0x80, (uint8_t)note, (uint8_t)vel};
    if (!units_here(u))
        return;
    unit[u].asked = now_ms;
    io.send(unit[u].port, m, 3);
}
void units_bend(int u, int by)
{
    const int x = by + 8192;
    uint8_t m[3] = {0xE0, (uint8_t)(x & 127), (uint8_t)(x >> 7)};
    if (!units_here(u) || unit[u].bend == by)
        return;
    unit[u].bend = by;
    io.send(unit[u].port, m, 3);
}

static void slot_msg(int u, int what, int slot)
{
    uint8_t m[6] = {0xF0, 0x7D, 0x51, (uint8_t)what, (uint8_t)slot, 0xF7};
    if (units_here(u))
        io.send(unit[u].port, m, 6);
    unit[u].asked = now_ms;
}
void units_keep(int u, int slot) { slot_msg(u, 5, slot & 3); }
void units_forget(int u, int slot) { slot_msg(u, 6, slot < 0 ? 0x7F : slot & 3); }

void units_show(int u)
{
    if (units_here(u))
        sysex(unit[u].port, 4);
}

void units_swap(int a, int b)
{
    Unit t = unit[a];
    unit[a] = unit[b];
    unit[b] = t;
    if (unit[a].port >= 0)
        port[unit[a].port].slot = a;
    if (unit[b].port >= 0)
        port[unit[b].port].slot = b;
}
void units_place(int u, uint32_t id) { unit[u].id = id; }

/* a unit said who it is: its old place; else one nobody has had; else one whose unit is away */
static void i_am(int k, uint32_t id, int version)
{
    int u, at = -1;
    for (u = 0; u < NU; u++)
        if (unit[u].id == id && (unit[u].port < 0 || unit[u].port == k))
            at = u;
    for (u = 0; u < NU && at < 0; u++)
        if (!unit[u].id && unit[u].port < 0)
            at = u;
    for (u = 0; u < NU && at < 0; u++)
        if (unit[u].port < 0)
            at = u;
    if (at < 0) {
        port[k].kind = IS_SPARE;
        return;
    }
    port[k].kind = IS_UNIT;
    port[k].slot = at;
    unit[at].id = id;
    unit[at].port = k;
    unit[at].version = version;
    memset(unit[at].val, 0xFF, sizeof unit[at].val);
    memset(unit[at].lean, 0, sizeof unit[at].lean);   /* (HELLO stood them up) */
    unit[at].bend = 0;
    memset(unit[at].meter, 0, sizeof unit[at].meter);
    unit[at].settled = now_ms + 1000;
    unit[at].touched = 0;
}

static void message(int k, uint8_t st, uint8_t a, uint8_t b)
{
    Port *p = &port[k];
    if (p->kind == IS_UNIT) {
        Unit *u = &unit[p->slot];
        int ch = st & 15, bank = ch == 0 ? 0 : ch >= 10 && ch <= 13 ? ch - 9 : -1;
        if ((st & 0xF0) != 0xB0)
            return;
        if (ch == 15) {
            if (a >= 20 && a < 26)
                u->meter[a - 20] = b;
            return;
        }
        if (bank < 0)
            return;
        /* (the notes it plays by itself are nobody's hand) */
        if (u->val[bank][a] != b && a != CC_NOTE && (a < CC_GOING || a >= CC_ON + NVOICE) && now_ms > u->settled && now_ms - u->asked > 300) {
            u->touched = now_ms;
            u->touched_bank = bank;
            u->touched_cc = a;
        }
        u->val[bank][a] = b;
    } else if (p->kind != IS_SPARE && strncmp(p->name, "Quartet", 7) && io.other) {
        io.other(st, a, b);       /* (an SP-1 not yet asked says things too: not a keyboard's) */
    }
}

void units_rx(int k, const uint8_t *b, int n)
{
    Port *p;
    if (k < 0 || k >= nport)
        return;
    p = &port[k];
    for (; n > 0; n--, b++) {
        if (*b >= 0xF8)
            continue;
        if (*b & 0x80) {
            if (*b == 0xF7 && p->sxn == 9 && p->sx[0] == 0x7D && p->sx[1] == 0x51 && p->sx[2] == 2 && p->kind != IS_UNIT)
                i_am(k, (uint32_t)p->sx[4] << 28 | (uint32_t)p->sx[5] << 21 | (uint32_t)p->sx[6] << 14 | (uint32_t)p->sx[7] << 7 | p->sx[8],
                     p->sx[3]);
            p->sxn = *b == 0xF0 ? 0 : -1;
            p->st = *b < 0xF0 ? *b : 0;
            p->nd = 0;
            continue;
        }
        if (p->sxn >= 0) {
            if (p->sxn < (int)sizeof p->sx)
                p->sx[p->sxn++] = *b;
            continue;
        }
        if (!p->st)
            continue;
        p->d[p->nd++] = *b;
        if (p->nd == ((p->st & 0xE0) == 0xC0 ? 1 : 2)) {
            message(k, p->st, p->d[0], p->nd == 2 ? p->d[1] : 0);
            p->nd = 0;
        }
    }
}

int units_ready(int u) { return units_here(u) && now_ms > unit[u].settled; }
static int keyboards, keyboard_gone;
int units_keyboard_gone(void)
{
    int was = keyboard_gone;
    keyboard_gone = 0;
    return was;
}

static void ask_all(void)
{
    int k, u;
    for (u = 0; u < NU; u++)
        unit[u].port = -1;
    for (k = 0; k < nport; k++) {
        port[k].kind = ASKING;
        port[k].slot = port[k].tries = 0;
        port[k].next = now_ms;
        port[k].st = 0;
        port[k].nd = 0;
        port[k].sxn = -1;
    }
}

void units_tick(uint32_t now)
{
    int k, n = io.count(), changed;
    char nm[48];
    now_ms = now ? now : 1;
    n = n > MAXPORT ? MAXPORT : n;
    /* ports come, gone, or renumbered; or we slept (the units have stood their leans up): everyone is asked again */
    changed = n != nport || now_ms - last_tick > 3000;
    for (k = 0; k < n; k++) {
        if (!io.name(k, nm, sizeof nm))
            nm[0] = 0;
        if (k >= nport || strcmp(nm, port[k].name)) {
            changed = 1;
            snprintf(port[k].name, sizeof port[k].name, "%s", nm);
        }
    }
    nport = n;
    last_tick = now_ms;
    for (n = k = 0; k < nport; k++)
        n += strncmp(port[k].name, "Quartet", 7) != 0;
    keyboard_gone |= n < keyboards;
    keyboards = n;
    if (changed)
        ask_all();
    for (k = 0; k < nport; k++)
        if (port[k].kind == ASKING && (int32_t)(now_ms - port[k].next) >= 0) {
            if (port[k].tries++ == 4) {
                port[k].kind = IS_OTHER;
                continue;
            }
            sysex(k, 1);
            port[k].next = now_ms + 700;
        }
    if ((int32_t)(now_ms - here_next) >= 0) {
        here_next = now_ms + 1000;
        for (k = 0; k < nport; k++)
            if (port[k].kind == IS_UNIT)
                sysex(k, 3);
    }
}
