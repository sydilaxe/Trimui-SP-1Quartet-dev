/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See play.h. */
#include "play.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "params.h"
#include "scenes.h"

Play play;
void (*play_chord)(void);

const Pair pair[NPAIR] = {
    {"FOLD / CUTOFF", CC_FOLD, CC_CUTOFF},        {"FM / RESONANCE", CC_FM, CC_RESONANCE},
    {"SYMMETRY / SLOPES", CC_SYMMETRY, CC_SLOPES}, {"DRIFT / PACE", CC_DRIFT, CC_PACE},
    {"MORPH / DRIVE", CC_MORPH, CC_DRIVE},        {"FEEDBACK / CROSS", CC_FEEDBACK, CC_CROSS},
    {"FINE / FOLD MOVE", CC_FINE, CC_FOLDMOVE},   {"LOW CUT / HIGH CUT", CC_LOWCUT, CC_HIGHCUT},
    {"MACRO 1 / MACRO 2", 128, 129},              {"MACRO 3 / MACRO 4", 130, 131},
};
const char *const layout_name[NLAYOUT] = {"ALL FOUR", "TWO EACH", "PLACE + TONE", "VOICE + TONE"};
const char *const keys_name[NKEYS] = {"SPREAD", "STACK", "ZONES", "ONE UNIT"};
const char *const bind_name[NBIND] = {"MACRO 1", "MACRO 2", "MACRO 3", "MACRO 4", "FOLD", "FM", "CUTOFF", "RESONANCE",
                                      "X/Y PAD ACROSS", "X/Y PAD UP", "SP-1 1 ON/OFF", "SP-1 2 ON/OFF", "SP-1 3 ON/OFF",
                                      "SP-1 4 ON/OFF", "ALL ON/OFF", "HOLD", "MOTION", "NEXT CHORD"};
static const float RANGE[3] = {0.12f, 0.25f, 0.5f}, GLIDE[3] = {0.12f, 0.5f, 1.8f};

typedef struct { float v[2][2]; int layout, pair[2]; } Hand;
static Hand base;
static int blocked[2];                                    /* after HOLD, a stick is nothing till it is let go */
static struct { Hand how; int touched; float at[LOOP_MAX][2][2]; } layer[NLAYER];
static int motion_down;                                   /* ticks the button has been down; 0 up */
static float knob[4], xy[2];                              /* a keyboard's: FOLD.. leans, and its X/Y pad */
static int xy_on;
#define CELLS 20                                          /* CC 12..31 */
static float want[NU][BANKS][CELLS], is[NU][BANKS][CELLS];
static float mstick[NMACRO];

typedef struct { int note, key, waits, owed; uint32_t age; } Voice;   /* key: what sounds it, -1 nothing of ours; waits: let go,
                                                           * but for the pedal */
static Voice voice[NU][NVOICE];
static uint8_t were[NU];                                  /* the voices START brings back */
static int pedal, wheel;
static uint32_t clock_;
/* an SP-1 that is MONO or UNISON shares its keys out itself, as one voice: the ones it has been told are down */
enum { UP, DOWN, WAITS, OWED };
typedef struct { uint8_t key[128]; int last; uint32_t age; } One;
static One one[NU];

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

void play_init(void)
{
    static const Macro M[NMACRO] = {
        {"BRIGHTEN", {{CC_CUTOFF, 0, 0, 40}, {CC_FOLD, 0, 0, 20}, {CC_RESONANCE, 0, 0, 15}, {CC_LOWCUT, 0, 0, 10}}, 0},
        {"ROUGHEN", {{CC_FM, 0, 0, 30}, {CC_FEEDBACK, 0, 0, 60}, {CC_DRIVE, 0, 0, 50}, {CC_CROSS, 0, 0, 20}}, 0},
        {"LOOSEN", {{CC_DRIFT, 0, 0, 60}, {CC_SLOPES, 0, 0, 40}, {CC_FOLDMOVE, 0, 0, 40}, {CC_FINE, 0, 0, 10}}, 0},
        {"SINK", {{CC_CUTOFF, 0, 0, -45}, {CC_EBB, 0, 0, 60}, {CC_FOLD, 0, 0, -30}, {CC_HIGHCUT, 0, 0, 30}}, 0},
    };
    int u, v;
    memset(&play, 0, sizeof play);
    memset(want, 0, sizeof want);
    memset(is, 0, sizeof is);
    memset(&base, 0, sizeof base);
    memset(knob, 0, sizeof knob);
    memset(xy, 0, sizeof xy);
    xy_on = blocked[0] = blocked[1] = 0;
    memcpy(play.macro, M, sizeof M);
    play.pair[1] = 1;
    play.range = play.glide = 1;
    play.learn = -1;
    pedal = wheel = 0;
    memset(one, 0, sizeof one);
    for (u = 0; u < NU; u++)
        for (v = 0; v < NVOICE; v++)
            voice[u][v] = (Voice){.key = -1};
    memset(were, 0, sizeof were);
}

/* ---- the leans */

static void lean(int u, int bank, int cc, float by)
{
    if (cc >= 128)
        mstick[cc - 128] += by;
    else if (cc_leans(bank, cc))
        want[u][bank][cc - 12] += by;
}
static void everywhere(int cc, float by)
{
    int u;
    if (cc >= 128)
        mstick[cc - 128] += by;
    else
        for (u = 0; u < NU; u++)
            lean(u, 0, cc, by);
}

/* four corners' weights for a place on a stick: all alike in the middle, one alone in its corner */
static void corners(const float at[2], float w[4])
{
    float x = 0.5f + 0.5f * clampf(at[0] * 1.42f, -1.0f, 1.0f), y = 0.5f + 0.5f * clampf(at[1] * 1.42f, -1.0f, 1.0f), top = 0.0f;
    int i;
    w[0] = (1 - x) * y; w[1] = x * y; w[2] = (1 - x) * (1 - y); w[3] = x * (1 - y);
    for (i = 0; i < 4; i++)
        top = w[i] > top ? w[i] : top;
    for (i = 0; i < 4; i++)
        w[i] /= top;
}

static void hand(const Hand *h)
{
    const Pair *a = &pair[h->pair[0]], *b = &pair[h->pair[1]];
    float w[4];
    int s, u, k;
    switch (h->layout) {
    case L_HALVES:                /* both sticks the left one's pair, on two units each */
        for (s = 0; s < 2; s++)
            for (u = 2 * s; u < 2 * s + 2; u++) {
                /* (a macro has units of its own: either stick moves it) */
                lean(u, 0, a->x, a->x >= 128 ? h->v[s][0] * 0.5f : h->v[s][0]);
                lean(u, 0, a->y, a->y >= 128 ? h->v[s][1] * 0.5f : h->v[s][1]);
            }
        break;
    case L_PLACE: case L_VOICES:  /* left: where; right: what (its place is as it is; only the tone has a range) */
        corners(h->v[0], w);
        if (b->x >= 128) {
            everywhere(b->x, h->v[1][0]);
            everywhere(b->y, h->v[1][1]);
            break;
        }
        for (u = 0; u < NU; u++)
            for (k = 0; k < 4; k++) {
                if (h->layout == L_PLACE && k != u)
                    continue;
                lean(u, h->layout == L_PLACE ? 0 : 1 + k, b->x, h->v[1][0] * w[k]);
                lean(u, h->layout == L_PLACE ? 0 : 1 + k, b->y, h->v[1][1] * w[k]);
            }
        break;
    default:
        everywhere(a->x, h->v[0][0]);
        everywhere(a->y, h->v[0][1]);
        everywhere(b->x, h->v[1][0]);
        everywhere(b->y, h->v[1][1]);
    }
}

static void now_hand(Hand *h)
{
    int s, i;
    float r = play.full ? 1.0f : RANGE[play.range];
    h->layout = play.layout;
    h->pair[0] = play.pair[0];
    h->pair[1] = play.pair[1];
    if (play.taken)
        blocked[1] = 1;
    for (s = 0; s < 2; s++) {
        if (blocked[s] && !(s && play.taken) && hypotf(play.stick[s][0], play.stick[s][1]) < 0.08f)
            blocked[s] = 0;
        for (i = 0; i < 2; i++)
            h->v[s][i] = blocked[s] ? 0.0f : play.stick[s][i] * (s == 0 && play.layout >= L_PLACE ? 1.0f : r);
    }
}

void play_hold(void)
{
    Hand h;
    if (play.held) {
        play.held = 0;
        xy_on = 0;
        return;
    }
    now_hand(&h);
    base = h;
    play.held = 1;
    blocked[0] = blocked[1] = 1;
}

static int same(const Hand *a, const Hand *b)
{
    return a->layout == b->layout && a->pair[0] == b->pair[0] && a->pair[1] == b->pair[1];
}
static int new_layer(void)
{
    if (play.layers == NLAYER)
        return 0;
    memset(&layer[play.layers], 0, sizeof layer[0]);
    now_hand(&layer[play.layers++].how);
    return 1;
}
/* where the sticks are, into the layer being made, on top of what an earlier turn of it left there. Sticks given something
 * else to move meanwhile: that is a layer of its own */
static void lay(const Hand *h, int at)
{
    int s, i, k = play.layers - 1;
    if (!same(h, &layer[k].how)) {
        if (!layer[k].touched)
            play.layers--;
        if (!new_layer()) {
            play.motion = M_LOOP;
            return;
        }
        k = play.layers - 1;
    }
    for (s = 0; s < 2; s++)
        for (i = 0; i < 2; i++) {
            layer[k].touched |= h->v[s][i] != 0.0f;
            layer[k].at[at][s][i] = clampf(layer[k].at[at][s][i] + h->v[s][i], -1.0f, 1.0f);
        }
}
static void motion_stop(void)
{
    play.motion = M_IDLE;
    play.layers = play.loop_n = play.loop_at = 0;
}
static void motion_loop(void)
{
    if (play.layers > 1 && !layer[play.layers - 1].touched)
        play.layers--;
    play.motion = M_LOOP;
}

void play_motion(int down)
{
    if (!down) {
        motion_down = 0;
        return;
    }
    motion_down = play.motion != M_IDLE;
    if (play.motion == M_IDLE) {
        motion_stop();
        new_layer();
        play.motion = M_REC;
    } else if (play.motion == M_REC && play.loop_n <= 5) {
        motion_stop();
    } else if (play.motion == M_LOOP) {
        if (new_layer())
            play.motion = M_OVER;
    } else {
        motion_loop();
    }
}
int play_motion_undo(void)
{
    if (play.motion != M_LOOP && play.motion != M_OVER)
        return 0;
    play.motion = M_LOOP;
    if (--play.layers == 0)
        motion_stop();
    return 1;
}

static int stays(int u);
static void quiet(int u, int v);
static void one_all(int u, int what);
static unsigned keyed(void);
static void owing(void)
{
    int u, v;
    if (units_keyboard_gone()) {
        play_let_go();
        wheel = 0;
    }
    for (u = 0; u < NU; u++) {
        if (units_ready(u))
            one_all(u, OWED);
        units_bend(u, keyed() >> u & 1 ? wheel : 0);      /* (what drones on underneath stays in tune) */
        for (v = 0; v < NVOICE && units_ready(u); v++)
            if (voice[u][v].owed) {
                voice[u][v].owed = 0;
                if (!stays(u) && voice[u][v].key >= 0)
                    quiet(u, v);
            }
    }
}

void play_tick(void)
{
    const float c = 1.0f - expf(-0.001f * TICK_MS / GLIDE[play.glide]);
    Hand h;
    int u, b, i, m, t;
    owing();
    memset(want, 0, sizeof want);
    memset(mstick, 0, sizeof mstick);
    now_hand(&h);
    if (motion_down && ++motion_down > 700 / TICK_MS) {
        motion_down = 0;
        motion_stop();
    }
    if (play.motion == M_REC) {
        lay(&h, play.loop_n);
        if (++play.loop_n == LOOP_MAX)
            motion_loop();
    }
    hand(&h);
    memcpy(play.out, h.v, sizeof h.v);
    if (play.held)
        hand(&base);
    if (play.motion == M_LOOP || play.motion == M_OVER) {
        for (i = 0; i < play.layers; i++) {
            memcpy(layer[i].how.v, layer[i].at[play.loop_at], sizeof layer[i].how.v);
            hand(&layer[i].how);
        }
        if (play.motion == M_OVER)
            lay(&h, play.loop_at);
        play.loop_at = (play.loop_at + 1) % play.loop_n;
    }
    if (xy_on) {                  /* the X/Y pad: the left stick's settings, on every unit */
        everywhere(pair[play.pair[0]].x, xy[0] * RANGE[play.range] * 2.0f);
        everywhere(pair[play.pair[0]].y, xy[1] * RANGE[play.range] * 2.0f);
    }
    for (i = 0; i < 4; i++)
        everywhere(CC_FOLD + i, knob[i]);
    for (m = 0; m < NMACRO; m++) {
        float v = clampf(play.macro[m].value + mstick[m], -1.0f, 1.0f);
        for (t = 0; t < NTARGET; t++) {
            const Target *to = &play.macro[m].to[t];
            if (to->cc && to->cc < 128)
                for (u = 0; u < NU; u++)
                    if (!to->unit || to->unit == u + 1)
                        lean(u, to->voice, to->cc, v * to->amount * 0.01f);
        }
    }
    for (u = 0; u < NU; u++)
        for (b = 0; b < BANKS; b++)
            for (i = 0; i < CELLS; i++) {
                float to = clampf(want[u][b][i], -1.0f, 1.0f), d = to - is[u][b][i];
                if (!units_here(u)) {
                    is[u][b][i] = 0.0f;
                    continue;
                }
                is[u][b][i] = fabsf(d) < 1.0f / 8192.0f ? to : is[u][b][i] + c * d;
                if (cc_leans(b, i + 12))
                    units_lean(u, b, i + 12, is[u][b][i] + scenes_between(u, b, i + 12));
            }
}

float play_now(int u, int bank, int cc) { return cc >= 12 && cc < 32 ? is[u][bank][cc - 12] : 0.0f; }

/* ---- voices */

void play_onoff(int only)
{
    int u, v, any = 0;
    for (u = 0; u < NU; u++)
        for (v = 0; v < NVOICE; v++)
            any |= (only < 0 || only == u) && (units_get(u, 0, CC_ON + v) >= 64 || units_get(u, 0, CC_GOING) >= 64);
    for (u = 0; u < NU; u++) {
        int m = 0;
        if ((only >= 0 && only != u) || !units_here(u))
            continue;
        if (units_get(u, 0, CC_SELF) > 0) {               /* (it knows which voices were its own) */
            units_set(u, 0, CC_GOING, any ? 0 : 127);
            for (v = 0; v < NVOICE && any; v++) {
                units_set(u, 0, CC_ON + v, 0);
                voice[u][v].key = -1;
            }
            continue;
        }
        for (v = 0; v < NVOICE; v++)
            m |= (units_get(u, 0, CC_ON + v) >= 64) << v;
        if (any)
            were[u] = m ? (uint8_t)m : were[u];
        for (v = 0; v < NVOICE; v++) {
            units_set(u, 0, CC_ON + v, !any && ((were[u] ? were[u] : 15) >> v & 1) ? 127 : 0);
            if (any)
                voice[u][v].key = -1;
        }
    }
}

/* ---- keys: shared among the units' voices */

static void strike(int u, int v, int note, int vel)
{
    voice[u][v].waits = voice[u][v].owed = 0;
    voice[u][v].note = voice[u][v].key = note;
    voice[u][v].age = ++clock_;
    units_note(u, v, note, vel);
}
/* (owed: let go while its SP-1 was being asked who it is, as all are when anything is plugged or unplugged. It is told
 * when it is back) */
static void quiet(int u, int v)
{
    if (!units_ready(u)) {
        voice[u][v].owed = 1;
        return;
    }
    voice[u][v].owed = 0;
    voice[u][v].waits = 0;
    units_note(u, v, voice[u][v].note, 0);
    voice[u][v].key = -1;
    voice[u][v].age = ++clock_;
}
/* played as a drone: a key's note stays */
static int stays(int u) { return units_get(u, 0, CC_KEYS) < 64; }
static int single(int u) { return units_get(u, 0, CC_VOICES) >= 43; }
static int sounding(int u)
{
    int v, n = 0;
    for (v = 0; v < NVOICE; v++)
        n += units_get(u, 0, CC_ON + v) >= 64;
    return n;
}
static void one_down(int u, int note, int vel)
{
    one[u].last = note;
    one[u].age = ++clock_;
    one[u].key[note] = stays(u) ? UP : DOWN;
    units_key(u, note, vel);
}
static void one_up(int u, int note)
{
    one[u].key[note] = units_ready(u) ? UP : OWED;
    one[u].age = ++clock_;
    if (units_ready(u))
        units_key(u, note, 0);
}
static void one_all(int u, int what)     /* let go every key that is */
{
    int k;
    for (k = 0; k < 128; k++)
        if (what < 0 ? one[u].key[k] != UP : one[u].key[k] == what)
            one_up(u, k);
}

/* a voice for a note, among some units: one not sounding (on the unit with the most of them), else the one that has had
 * its note the longest */
static void give(unsigned units, int note, int vel)
{
    int u, v, bu = -1, bv = 0, bfree = -1;
    uint32_t age = 0;
    for (u = 0; u < NU; u++) {
        int fr = 0;
        if (!(units >> u & 1) || !units_here(u))
            continue;
        if (single(u)) {
            int f = sounding(u) ? 0 : NVOICE;
            if (bu < 0 || f > bfree || (f == bfree && one[u].age < age)) {
                bu = u; bv = 0; bfree = f; age = one[u].age;
            }
            continue;
        }
        for (v = 0; v < NVOICE; v++) {
            if (voice[u][v].key >= 0 && units_get(u, 0, CC_ON + v) < 64)
                voice[u][v].key = -1;       /* (let go by hand, on the SP-1) */
            fr += units_get(u, 0, CC_ON + v) < 64;
        }
        for (v = 0; v < NVOICE; v++) {
            int f = units_get(u, 0, CC_ON + v) < 64 ? fr : 0;
            if (bu < 0 || f > bfree || (f == bfree && voice[u][v].age < age)) {
                bu = u; bv = v; bfree = f; age = voice[u][v].age;
            }
        }
    }
    if (bu >= 0 && single(bu))
        one_down(bu, note, vel);
    else if (bu >= 0)
        strike(bu, bv, note, vel);
}

/* the units the keys are for: those played as synths, so that the others drone on underneath; if none is, all */
static unsigned keyed(void)
{
    unsigned all = 0, synth = 0;
    int u;
    for (u = 0; u < NU; u++) {
        all |= (unsigned)units_here(u) << u;
        synth |= (unsigned)(units_here(u) && !stays(u)) << u;
    }
    if (play.keys == KEYS_ONE && units_here(play.chosen))
        return 1u << play.chosen;
    all = synth ? synth : all;
    return play.keys == KEYS_ONE ? all & (0u - all) : all;
}

static void key_down(int note, int vel)
{
    const unsigned to = keyed();
    int u, v, n = 0, here[NU], was = 0;
    for (u = 0; u < NU; u++) {
        if (!(to >> u & 1))
            continue;
        here[n++] = u;
        if (single(u)) {          /* (as a drone, the same key again lets it go: the SP-1 does that) */
            if (stays(u) && sounding(u) && one[u].last == note)
                one_down(u, note, vel), was = 1;
            continue;
        }
        for (v = 0; v < NVOICE; v++)
            if (voice[u][v].key == note && units_get(u, 0, CC_ON + v) >= 64) {
                /* again: let go; struck again if keys are held, or its sound has died away by itself */
                int sus = units_get(u, 0, CC_SUSTAIN);
                if (stays(u) && (sus < 0 || sus > 2))
                    quiet(u, v);
                else
                    strike(u, v, note, vel);
                was = 1;
            }
    }
    if (!n || was || note < 12 || note > 96)
        return;
    switch (play.keys) {
    case KEYS_STACK:
        for (u = 0; u < n; u++)
            give(1u << here[u], note, vel);
        break;
    case KEYS_ZONES: {            /* the two octaves round middle C, shared out from the left */
        int z = (note - 48) * n / 25;
        give(1u << here[z < 0 ? 0 : z >= n ? n - 1 : z], note, vel);
        break;
    }
    default:
        give(to, note, vel);
    }
}
static void key_up(int note)
{
    int u, v;
    for (u = 0; u < NU; u++) {
        if (one[u].key[note] == DOWN) {
            if (pedal)
                one[u].key[note] = WAITS;
            else
                one_up(u, note);
        }
        for (v = 0; v < NVOICE && !(units_ready(u) && stays(u)); v++)
            if (voice[u][v].key == note) {
                if (pedal)
                    voice[u][v].waits = 1;
                else
                    quiet(u, v);
            }
    }
}
static void pedalled(int down)
{
    int u, v;
    pedal = down;
    for (u = 0; u < NU && !down; u++) {
        one_all(u, WAITS);
        for (v = 0; v < NVOICE; v++)
            if (voice[u][v].waits && voice[u][v].key >= 0)
                quiet(u, v);
    }
}
void play_swap(int a, int b)
{
    uint8_t w = were[a];
    int v;
    were[a] = were[b];
    were[b] = w;
    One o = one[a];
    one[a] = one[b];
    one[b] = o;
    for (v = 0; v < NVOICE; v++) {
        Voice t = voice[a][v];
        voice[a][v] = voice[b][v];
        voice[b][v] = t;
    }
}
void play_let_go(void)
{
    int u, v;
    pedal = 0;
    for (u = 0; u < NU; u++) {
        one_all(u, -1);
        for (v = 0; v < NVOICE && !(units_ready(u) && stays(u)); v++)
            if (voice[u][v].key >= 0)
                quiet(u, v);
    }
}
void play_keys_off(void)
{
    int u, v;
    pedal = wheel = 0;            /* (or a keyboard pulled out with it down would leave it so) */
    for (u = 0; u < NU; u++) {
        one_all(u, -1);
        for (v = 0; v < NVOICE; v++)
            if (single(u))
                units_set(u, 0, CC_ON + v, 0);
            else if (voice[u][v].key >= 0)
                quiet(u, v);
    }
}

/* ---- a keyboard's messages */

static void turned(int b, int v)
{
    if (b < B_FOLD) {
        play.macro[b].value = (float)v / 127.0f;
    } else if (b <= B_RESONANCE) {
        knob[b - B_FOLD] = v == 64 ? 0.0f : (float)(v - 64) / 64.0f * 0.5f;   /* (the middle: no lean; half the fader each way) */
    } else {
        if (!xy_on)
            xy[0] = xy[1] = 0.0f;
        xy[b - B_XY_X] = (float)(v - 64) / 64.0f;
        xy_on = 1;
    }
}
static void pressed(int b)
{
    if (b <= B_PAD4)
        play_onoff(b - B_PAD1);
    else if (b == B_ONOFF)
        play_onoff(-1);
    else if (b == B_HOLD)
        play_hold();
    else if (b == B_MOTION)
        play_motion(1);
    else if (play_chord)
        play_chord();
}

void play_midi(uint8_t st, uint8_t d1, uint8_t d2)
{
    static uint8_t first[16][128], seen[16][128];         /* a knob counts as moved only once it has moved a little */
    int b, type = st & 0xF0, ch = st & 15;
    if (type == 0x80 || (type == 0x90 && d2 == 0)) {
        for (b = B_PAD1; b < NBIND; b++)
            if (play.bind[b].st == (0x90 | ch) && play.bind[b].num == d1) {
                if (b == B_MOTION)
                    play_motion(0);
                return;
            }
        key_up(d1);
        return;
    }
    if (type == 0xE0)
        wheel = (d2 << 7 | d1) - 8192;
    if (type != 0x90 && type != 0xB0)
        return;
    if (play.learn >= 0) {
        int k = play.learn;
        if (k < B_PAD1) {
            if (type != 0xB0 || d1 >= 120 || d1 == 64)    /* (the pedal is no knob) */
                return;
            if (!seen[ch][d1]) {
                seen[ch][d1] = 1;
                first[ch][d1] = d2;
                return;
            }
            if (abs((int)d2 - first[ch][d1]) < 6)
                return;
        } else if (type == 0xB0 && d2 < 64) {
            return;               /* (a pad may send either; its press is what counts) */
        }
        for (b = 0; b < NBIND; b++)
            if (play.bind[b].st == st && play.bind[b].num == d1)
                play.bind[b].st = 0;
        play.bind[k].st = st;
        play.bind[k].num = d1;
        play.learn = k + 1 < NBIND ? k + 1 : -1;
        memset(seen, 0, sizeof seen);
        return;
    }
    for (b = 0; b < NBIND; b++)
        if (play.bind[b].st == st && play.bind[b].num == d1) {
            if (b < B_PAD1)
                turned(b, d2);
            else if (type == 0x90 || d2 >= 64)
                pressed(b);
            return;
        }
    if (type == 0x90)
        key_down(d1, d2);
    else if (d1 == 64)
        pedalled(d2 >= 64);
    else if (d1 == 1)             /* the mod wheel, unless it has been learned as something else */
        turned(B_MACRO1, d2);
    else if (d1 == 123 || d1 == 120)
        play_keys_off();
}

/* ---- kept between runs */

void play_save(FILE *f)
{
    int m, t, b;
    fprintf(f, "sticks %d %d %d %d %d\nkeys %d\n", play.layout, play.pair[0], play.pair[1], play.range, play.glide, play.keys);
    for (m = 0; m < NMACRO; m++)
        for (t = 0; t < NTARGET; t++) {
            const Target *q = &play.macro[m].to[t];
            fprintf(f, "macro %d %d %d %d %d %d\n", m, t, q->cc, q->unit, q->voice, q->amount);
        }
    for (b = 0; b < NBIND; b++)
        if (play.bind[b].st)
            fprintf(f, "bind %d %d %d\n", b, play.bind[b].st, play.bind[b].num);
}
void play_load(const char *key, const char *rest)
{
    int a[6] = {0}, n = sscanf(rest, "%d %d %d %d %d %d", a, a + 1, a + 2, a + 3, a + 4, a + 5);
#define IN(i, hi) (a[i] >= 0 && a[i] < (hi))
    if (!strcmp(key, "sticks") && n == 5 && IN(0, NLAYOUT) && IN(1, NPAIR) && IN(2, NPAIR) && IN(3, 3) && IN(4, 3)) {
        play.layout = a[0]; play.pair[0] = a[1]; play.pair[1] = a[2]; play.range = a[3]; play.glide = a[4];
    } else if (!strcmp(key, "keys") && n >= 1 && IN(0, NKEYS)) {
        play.keys = a[0];
    } else if (!strcmp(key, "macro") && n == 6 && IN(0, NMACRO) && IN(1, NTARGET) && (a[2] == 0 || cc_leans(0, a[2])) &&
               IN(3, NU + 1) && IN(4, BANKS) && a[5] >= -100 && a[5] <= 100) {
        play.macro[a[0]].to[a[1]] = (Target){a[2], a[3], a[4], a[5]};
    } else if (!strcmp(key, "bind") && n == 3 && IN(0, NBIND) && a[1] >= 0x90 && a[1] <= 0xBF && IN(2, 128)) {
        play.bind[a[0]].st = (uint8_t)a[1]; play.bind[a[0]].num = (uint8_t)a[2];
    }
#undef IN
}
