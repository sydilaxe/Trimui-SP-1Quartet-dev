/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See scenes.h. */
#include "scenes.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "params.h"
#include "play.h"

Scene scene[NSCENE];
Morph morph;
static const float SECONDS[NTIME - 1] = {0, 5, 15, 30, 60, 120, 300, 600};
const char *const time_name[NTIME] = {"AT ONCE", "5 SECONDS", "15 SECONDS", "30 SECONDS", "1 MINUTE", "2 MINUTES", "5 MINUTES", "10 MINUTES", "BY HAND"};
/* what can't glide changes over at one point of the way, on each SP-1 at another */
static const float TURN[NU] = {0.35f, 0.65f, 0.5f, 0.8f};

typedef struct { Set s[MAXSET]; int n; } Part;
static Part part[NSCENE][NU];
static char dir[400];

enum { GLIDES, TURNS };
typedef struct { uint8_t bank, cc, a, b, last, kind, off, due; } Num;    /* off: a hand has it; due: to be sent, having turned */
typedef struct {
    uint32_t id;
    int n, next, side, end, patch, self[2], quiet[2];     /* self: SELF is up there; quiet: up, but stopped */
    char was[NAMELEN];
    Num k[MAXSET];
} Run;
static Run run_[NU];
static float between[NU][BANKS][20];
static int ours, tick;

static int turns(int bank, int cc)
{
    if (!bank && cc >= CC_LEVEL && cc < CC_LEVEL + 16)
        return (cc - CC_LEVEL) % 4 == 1 || (cc - CC_LEVEL) % 4 == 2;     /* RATIO, OCTAVE */
    return cc == CC_CHORD || cc == CC_ROOT || cc == CC_WAVE || cc == CC_FILTER || cc == CC_NOTE || cc == CC_KEYS || cc == CC_VOICES ||
           cc == CC_SCALE || cc == CC_GOING || (cc >= CC_ON && cc < CC_ON + NVOICE);
}
static int numbers(Set *k)
{
    int n = sounds_keys(k), v;
    for (v = 0; v < NVOICE; v++)
        k[n++] = (Set){0, (uint8_t)(CC_ON + v), 0};
    k[n++] = (Set){0, CC_GOING, 0};
    return n;
}
/* all an SP-1 has; 0: not all of it heard yet */
static int now(int u, Part *p)
{
    int i, n = numbers(p->s), v;
    p->n = 0;
    if (!units_ready(u) || sounds_busy(u))
        return 0;
    for (i = 0; i < n; i++) {
        if ((v = units_get(u, p->s[i].bank, p->s[i].cc)) < 0 && !units_newer(p->s[i].cc))
            return 0;
        if (v >= 0)
            p->s[p->n++] = (Set){p->s[i].bank, p->s[i].cc, (uint8_t)v};
    }
    return 1;
}
static int find(const Part *p, int bank, int cc)
{
    int i;
    for (i = 0; i < p->n; i++)
        if (p->s[i].bank == bank && p->s[i].cc == cc)
            return p->s[i].val;
    return -1;
}

static void path(char *out, int n, int i) { snprintf(out, (size_t)n, "%s/%d.txt", dir, i + 1); }
static void read_scene(int i)
{
    char p[460], line[80];
    int u = -1, at, b, c, v;
    FILE *f;
    memset(&scene[i], 0, sizeof scene[i]);
    memset(part[i], 0, sizeof part[i]);
    path(p, sizeof p, i);
    if (!(f = fopen(p, "r")))
        return;
    if (!fgets(line, sizeof line, f) || strncmp(line, "quartet scene 1", 15)) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "part", 4)) {
            at = 0;
            if (sscanf(line, "part %d %n", &u, &at) != 1 || !at || u < 0 || u >= NU) {
                u = -1;
                continue;
            }
            part[i][u].n = 0;
            line[strcspn(line, "\r\n")] = 0;
            snprintf(scene[i].name[u], NAMELEN, "%.12s", (int)strlen(line) > at ? line + at : "");
            for (c = 0; scene[i].name[u][c]; c++)
                if (scene[i].name[u][c] < 32 || scene[i].name[u][c] > 126)
                    scene[i].name[u][c] = '-';
        } else if (u >= 0 && part[i][u].n < MAXSET && sscanf(line, "%d %d %d", &b, &c, &v) == 3 && b >= 0 && b < BANKS && c >= 0 && c < 120 &&
                   v >= 0 && v < 128 && find(&part[i][u], b, c) < 0) {
            part[i][u].s[part[i][u].n++] = (Set){(uint8_t)b, (uint8_t)c, (uint8_t)v};
            scene[i].mask |= 1 << u;
        }
    }
    fclose(f);
}

static void hand(int u, int bank, int cc)
{
    int i;
    if (ours)
        return;
    if (cc == CC_PATCH) {
        scenes_drop(u);
        return;
    }
    for (i = 0; i < run_[u].n; i++)
        if (run_[u].k[i].bank == bank && run_[u].k[i].cc == cc)
            run_[u].k[i].off = 1;
}

void scenes_init(const char *d)
{
    int i;
    snprintf(dir, sizeof dir, "%s", d);
    memset(run_, 0, sizeof run_);
    memset(between, 0, sizeof between);
    morph = (Morph){.to = -1, .at = 0, .time = 3};
    ours = tick = 0;
    units_hand = hand;
    for (i = 0; i < NSCENE; i++)
        read_scene(i);
}

int scenes_store(int i)
{
    static Part p[NU];
    char to[460], t[470];
    int u, k, mask = 0, ok;
    FILE *f;
    for (u = 0; u < NU; u++)
        if (units_here(u)) {
            if (!now(u, &p[u]))
                return 0;
            mask |= 1 << u;
        }
    if (!mask || i < 0 || i >= NSCENE)
        return 0;
    path(to, sizeof to, i);
    snprintf(t, sizeof t, "%s.new", to);
    if (!(f = fopen(t, "w")))
        return 0;
    fprintf(f, "quartet scene 1\n");
    for (u = 0; u < NU; u++) {
        if (!(mask >> u & 1))
            continue;
        fprintf(f, "part %d %s\n", u, sounds_label(u));
        for (k = 0; k < p[u].n; k++)
            fprintf(f, "%d %d %d\n", p[u].s[k].bank, p[u].s[k].cc, p[u].s[k].val);
    }
    ok = !fflush(f) && !fsync(fileno(f));
    ok &= !fclose(f);
    if (!ok || rename(t, to)) {
        unlink(t);
        return 0;
    }
    read_scene(i);
    if (morph.to == i)                    /* (where we were going has moved: what is under way goes no further) */
        for (morph.to = -1, u = 0; u < NU; u++)
            scenes_drop(u);
    return 1;
}
int scenes_delete(int i)
{
    char p[460];
    int u;
    path(p, sizeof p, i);
    if (unlink(p))
        return 0;
    read_scene(i);
    if (morph.to == i)
        for (morph.to = -1, u = 0; u < NU; u++)
            scenes_drop(u);
    return 1;
}

void scenes_drop(int u)
{
    int o, any = 0;
    run_[u].n = 0;
    memset(between[u], 0, sizeof between[u]);
    for (o = 0; o < NU; o++)
        any |= run_[o].n;
    if (!any)
        morph.to = -1;
}
void scenes_swap(int a, int b)
{
    Run r = run_[a];
    run_[a] = run_[b];
    run_[b] = r;
    memset(between, 0, sizeof between);
}

int scenes_go(int i)
{
    static Part p;
    int u, k, n = 0, v;
    for (u = 0; u < NU; u++)
        if (scene[i].mask >> u & 1 && units_here(u) && (!units_ready(u) || sounds_busy(u)))
            return 0;
    for (u = 0; u < NU; u++)
        scenes_drop(u);
    for (u = 0; u < NU; u++) {
        Run *r = &run_[u];
        if (!(scene[i].mask >> u & 1) || !now(u, &p))
            continue;
        memset(r, 0, sizeof *r);
        r->id = unit[u].id;
        r->patch = units_get(u, 0, CC_PATCH);
        snprintf(r->was, sizeof r->was, "%s", sounds_label(u));
        r->self[0] = find(&p, 0, CC_SELF) > 0;
        r->self[1] = find(&part[i][u], 0, CC_SELF) > 0;
        r->quiet[0] = r->self[0] && find(&p, 0, CC_GOING) < 64;
        r->quiet[1] = r->self[1] && find(&part[i][u], 0, CC_GOING) < 64;
        for (k = 0; k < p.n; k++) {
            const Set s = p.s[k];
            if ((v = find(&part[i][u], s.bank, s.cc)) < 0)
                continue;                 /* (kept from an SP-1 with older firmware) */
            /* (a SELF that is up but stopped must not begin on the way) */
            r->k[r->n++] = (Num){s.bank, s.cc, s.val, (uint8_t)v, s.val,
                                 turns(s.bank, s.cc) || (!s.bank && s.cc == CC_SELF && (r->quiet[0] || r->quiet[1])) ? TURNS : GLIDES, 0, 0};
        }
        n += r->n > 0;
    }
    morph.to = n ? i : -1;
    morph.at = n && !morph.time ? 1.0f : 0.0f;
    return n;
}

static void send(int u, Num *k, int v)
{
    ours = 1;
    units_set(u, k->bank, k->cc, v);
    ours = 0;
    k->last = (uint8_t)v;
}
/* the turn: whose notes are its own choosing has none to be given */
static int turn(int u, const Run *r, Num *k)
{
    const int w = r->side ? k->b : k->a, note = k->cc == CC_NOTE || (!k->bank && k->cc >= CC_ON && k->cc < CC_ON + NVOICE);
    k->due = 0;
    if ((note && r->self[r->side] && !r->quiet[r->side]) || (k->cc == CC_GOING && !r->self[r->side]) || units_get(u, k->bank, k->cc) == w)
        return 0;
    send(u, k, w);
    return 1;
}
static void one(int u, Run *r)
{
    const float at = morph.at;
    const int side = at >= 1.0f || (at > 0.0f && at >= TURN[u] - (r->side ? 0.03f : 0.0f)), end = at >= 1.0f ? 1 : at <= 0.0f ? -1 : 0;
    int i, left = 24, first = r->next;
    if (side != r->side || (end && end != r->end && r->self[!side] && !r->self[side])) {
        /* (SELF gone at last: its voices once more, as they are to be) */
        for (i = 0; i < r->n; i++)
            r->k[i].due |= r->k[i].kind == TURNS && (side != r->side || r->k[i].cc == CC_NOTE || (r->k[i].cc >= CC_ON && r->k[i].cc < CC_ON + NVOICE));
        if (side != r->side) {
            char t[NAMELEN];
            snprintf(t, sizeof t, "SCENE %d", (morph.to + 1) % 10);
            sounds_call(u, side ? t : r->was);
        }
        r->side = side;
        first = r->next = 0;              /* (from the chord on: it takes the voices' notes back) */
    }
    r->end = end;
    for (i = 0; i < r->n; i++) {
        Num *k = &r->k[(first + i) % r->n];
        const int v = units_get(u, k->bank, k->cc), cell = k->cc >= CC_MORPH && k->cc <= CC_HIGHCUT ? k->cc - CC_MORPH : -1;
        float w, *over = cell >= 0 ? &between[u][k->bank][cell] : NULL;
        int sent = 0;
        if (k->off || v < 0) {
            if (over)
                *over = 0.0f;
            continue;
        }
        if (k->kind == TURNS) {
            if (k->due && left)
                left -= turn(u, r, k);
            else if (k->due && left == 0)
                left = -1, r->next = (first + i) % r->n;
            continue;
        }
        if (k->a == k->b)
            continue;
        if (abs(v - k->last) > 3) {       /* a fader on the SP-1 */
            k->off = 1;
            if (over)
                *over = 0.0f;
            continue;
        }
        w = (float)k->a + (float)(k->b - k->a) * at;
        if (fabsf(w - (float)k->last) > 0.6f || (end && (int)lroundf(w) != k->last)) {
            if (left > 0) {
                send(u, k, (int)lroundf(w));
                left--;
                sent = 1;
            } else if (left == 0) {
                left = -1, r->next = (first + i) % r->n;
            }
        }
        if (over && (sent || end || ((tick + i) & 1))) {
            const float d = w - (float)k->last;
            *over = fabsf(d) > 1.01f || !cc_leans(k->bank, k->cc) ? 0.0f : k->bank ? d / 64.0f : k->cc == CC_GATE ? d / 128.0f : d / 127.0f;
        }
    }
    if (left >= 0)
        r->next = 0;
}

void scenes_tick(float push)
{
    const float dt = 0.001f * TICK_MS;
    int u;
    tick++;
    if (morph.to < 0)
        return;
    if (fabsf(push) > 0.12f)              /* (all of it in four seconds, pushed right over) */
        morph.at += dt * push * fabsf(push) / 4.0f;
    else if (morph.time < NTIME - 1)
        morph.at = SECONDS[morph.time] > 0.0f ? morph.at + dt / SECONDS[morph.time] : 1.0f;
    morph.at = morph.at < 0.0f ? 0.0f : morph.at > 1.0f ? 1.0f : morph.at;
    for (u = 0; u < NU; u++) {
        Run *r = &run_[u];
        if (!r->n || !units_ready(u))     /* (away for a moment, the hub being changed: it goes on from there) */
            continue;
        if (unit[u].id != r->id || units_get(u, 0, CC_PATCH) != r->patch)
            scenes_drop(u);               /* (another SP-1, or its own buttons gave it another sound) */
        else
            one(u, r);
    }
}
float scenes_between(int u, int bank, int cc) { return cc >= CC_MORPH && cc <= CC_HIGHCUT ? between[u][bank][cc - CC_MORPH] : 0.0f; }
