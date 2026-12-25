/* SPDX-License-Identifier: GPL-3.0-or-later */
/* An SP-1 on the desktop: the firmware's own sound and link code (third_party/quartet), with its flash slots in memory. Built
 * as a shared library and loaded once for each unit, so each has a state of its own. */
#include <string.h>
#include "link.h"
#include "west.h"

static void (*out)(const uint8_t *b, int n, void *ud);
static void *out_ud;
static uint8_t slot[4][WEST_SOUND];
static int kept, now_p, vol = 18, shown;

static bool sendp(const uint8_t p[4])
{
    static const int N[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
    out(p + 1, N[p[0] & 15], out_ud);
    return true;
}
static int volume(int s) { if (s >= 0) vol = s; return vol; }
static void moved(int s) { (void)s; }
static void show(void) { shown++; }
static int patch(int p)
{
    if (p >= 0 && p < 8) { west_patch(p); now_p = p; }
    else if (p >= 8 && p < 12 && (kept >> (p - 8) & 1) && west_bring(slot[p - 8], WEST_SOUND)) now_p = p;
    return now_p;
}
static int keep(int s, int w)
{
    if (w == LINK_KEEP) { west_keep(slot[s]); kept |= 1 << s; now_p = 8 + s; }
    if (w == LINK_FORGET) kept &= ~(1 << s);
    if (w == LINK_RESET) { kept = 0; west_chord(0); west_root(38 - west_root_now()); patch(0); }
    return kept;
}
static const struct link_io IO = {sendp, volume, moved, patch, keep, show};

void sp1_on(uint32_t id, void (*o)(const uint8_t *, int, void *), void *ud)       /* power on; the slots stay */
{
    out = o; out_ud = ud;
    west_unit(id); west_init(); now_p = 0;
    patch(8);
    link_init(&IO, id);
}
void sp1_rx(const uint8_t *b, int n)      /* one whole message, as a USB host's driver packs it */
{
    uint8_t p[4];
    if (b[0] != 0xF0) {
        p[0] = b[0] >> 4; p[1] = b[0]; p[2] = n > 1 ? b[1] : 0; p[3] = n > 2 ? b[2] : 0;
        link_packet(p);
        return;
    }
    for (; n > 0; b += 3, n -= 3) {
        int k = n > 3 ? 3 : n;
        memset(p, 0, 4);
        p[0] = (uint8_t)(n > 3 ? 4 : 4 + k);
        memcpy(p + 1, b, (size_t)k);
        link_packet(p);
    }
}
void sp1_run(uint32_t ms) { west_tick(ms); link_run(ms); }
void sp1_audio(float *l, float *r, int n) { west_render(l, r, (uint32_t)n); }
void sp1_fader(int s, float v) { west_set(s, v); }
float sp1_get(int s) { return west_get(s); }
float sp1_lean(int s) { return west_leaning(s); }
int sp1_note(int v) { return west_note_now(v); }
int sp1_voice(int v) { return west_voice_on(v) != 0; }
int sp1_shown(void) { return shown; }
int sp1_kept(void) { return kept; }
int sp1_filter(int v) { return v < 0 ? west_filter_now() : west_voice_filter_now(v); }
float sp1_level(int v) { return west_voice_level(v); }
