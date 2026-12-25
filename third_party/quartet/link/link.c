/* SPDX-License-Identifier: MIT */
/* The link (link.h; docs/link.md). Every number a unit has is a control change; both ends send what changes. The unit
 * compares what it has with what the app was last told, so a message with no room now goes later, as its newest value. */
#include <string.h>
#include "link.h"
#include "west.h"

#define CC_VOLUME 7
#define CC_DEEP 12                       /* 12..18: MORPH, FEEDBACK, CROSS, DRIVE, FINE, FOLDMOVE, GATE */
#define CC_PAGES 20                      /* 20..31: pages 1 to 3, fader by fader */
/* page 5 and what goes with it: ATTACK, DECAY, SUSTAIN, RELEASE where MIDI has them, near enough; VELOCITY, KEYS; GLIDE and
 * DETUNE where it has those, VOICES; page 6, SELF, RANGE, LENGTH, SCALE */
static const uint8_t PLAY_CC[W_NSET - W_ATTACK] = {73, 75, 70, 72, 76, 77, 5, 78, 94, 3, 9, 118, 119};
#define CC_PEDAL 64                      /* to the unit only */
#define CC_GOING 79                      /* playing by itself; sent to a unit with SELF up: PLAY's on and off */
#define CC_VOICE_ON 80                   /* 80..83 */
#define CC_FILTER 84
#define CC_WAVE 85
#define CC_CHORD 86
#define CC_PATCH 87
#define CC_KEPT 88                       /* which of its four slots have a sound: a bit each; to the app only */
#define CC_ROOT 89                       /* its MIDI note */
#define CC_NOTE 90                       /* a voice's own note; 0: the chord's */
#define CC_OWN 102                       /* 102..117: voice 1's LEVEL, RATIO, OCTAVE, PAN, voice 2's ... */
#define CC_ALL_OFF 123
#define FINE 32                          /* a CC's low seven bits: its number and this */
#define LEAN_CH 14                       /* leans' channel (15 to a musician): the same CCs, 64 the middle */
#define METER_CH 15                      /* the meters' channel (16 to a musician): nothing else is on it */
#define PER_RUN 8                        /* messages a turn, at most */
#define APP_MS 4000u
#define METER_MS 50u

/* channels, from 0 (a musician counts from 1) */
#define LEAN_VOICE_CH 6                  /* 6..9: leans on voice 1's timbre, voice 2's ... */
#define VOICE_CH 10                      /* 10..13: voice 1's timbre, voice 2's ... */

enum { S_PATCH, S_KEPT, S_WAVE, S_CHORD, S_ROOT, S_VOLUME, S_GOING, S_ON, S_FILTER = S_ON + WEST_NV, S_VWAVE, S_VFILTER = S_VWAVE + WEST_NV,
       S_NOTE = S_VFILTER + WEST_NV, S_SET = S_NOTE + WEST_NV };
_Static_assert(W_VOICE == 12 && W_OWN == 28, "the CC numbers follow west.h's settings");
#define NS (S_SET + W_NSET)
/* a voice's timbre has the unit's numbers for the same things: T_FOLD, T_FM, T_CUTOFF, T_RESONANCE, T_SYMMETRY and
 * the deep ones, as west.h has them */
static const uint8_t OWN_CC[WEST_NOWN] = {CC_PAGES + W_FOLD, CC_PAGES + W_FM, CC_PAGES + W_CUTOFF, CC_PAGES + W_RESONANCE,
                                          CC_PAGES + W_SYMMETRY, CC_DEEP, CC_DEEP + 1, CC_DEEP + 2, CC_DEEP + 3, CC_DEEP + 4,
                                          CC_DEEP + 5, CC_DEEP + 6};

static const struct link_io *io;
static uint32_t unit, heard, metered;
static int16_t told[NS];                 /* what the app has; -1: nothing */
static bool have_app, just_heard, answer;
static uint8_t sx[8];                    /* a SysEx coming in */
static int sx_n;                         /* -1: not in one, or too long to be ours */
static uint8_t meter[6];
static uint8_t coarse[W_NSET];           /* the leans' high halves */

/* where a number goes: its channel and its CC */
static int cc_of(int s)
{
    static const uint8_t ONE[S_ON] = {CC_PATCH, CC_KEPT, CC_WAVE, CC_CHORD, CC_ROOT, CC_VOLUME, CC_GOING};
    if (s < S_ON)
        return ONE[s];
    if (s < S_FILTER)
        return CC_VOICE_ON + s - S_ON;
    if (s == S_FILTER)
        return CC_FILTER;
    if (s < S_VFILTER)
        return CC_WAVE;
    if (s < S_NOTE)
        return CC_FILTER;
    if (s < S_SET)
        return CC_NOTE;
    s -= S_SET;
    if (s >= W_ATTACK)
        return PLAY_CC[s - W_ATTACK];
    if (s >= W_DEEP)
        return CC_DEEP + s - W_DEEP;
    return s < W_VOICE ? CC_PAGES + s : s < W_OWN ? CC_OWN + s - W_VOICE : OWN_CC[(s - W_OWN) % WEST_NOWN];
}
static int ch_of(int s)
{
    if (s >= S_VWAVE && s < S_SET)
        return VOICE_CH + (s - S_VWAVE) % WEST_NV;
    s -= S_SET;
    return s >= W_OWN && s < W_DEEP ? VOICE_CH + (s - W_OWN) / WEST_NOWN : 0;
}

static int seven(float x) { return x <= 0.0f ? 0 : x >= 1.0f ? 127 : (int)(x * 127.0f + 0.5f); }

/* settings whose middle is a place: a voice's timbre, and GATE */
static bool middle(int s) { return (s >= W_OWN && s < W_DEEP) || s == W_GATE; }

static int value_of(int s)
{
    switch (s) {
    case S_PATCH: return io->patch(-1);
    case S_KEPT: return io->keep(0, LINK_MASK);
    case S_WAVE: return west_wave_now();
    case S_CHORD: return west_chord_now();
    case S_ROOT: return west_root_now();
    case S_GOING: return west_going() ? 127 : 0;
    case S_VOLUME: return (io->volume(-1) * 127 + 10) / 20;
    default: break;
    }
    if (s < S_FILTER)
        return west_voice_on(s - S_ON) ? 127 : 0;
    if (s == S_FILTER)
        return west_filter_now();
    if (s < S_VFILTER)
        return west_voice_wave_now(s - S_VWAVE) + 1;
    if (s < S_NOTE)
        return west_voice_filter_now(s - S_VFILTER) + 1;
    if (s < S_SET)
        return west_note_now(s - S_NOTE) < 0 ? 0 : west_note_now(s - S_NOTE);
    s -= S_SET;
    if (middle(s)) {                    /* 64 is the middle, exactly */
        int v = (int)(west_get(s) * 128.0f + 0.5f);
        return v > 127 ? 127 : v;
    }
    return seven(west_get(s));
}

static bool say(int ch, int cc, int val)
{
    uint8_t p[4] = {0x0B, (uint8_t)(0xB0 | ch), (uint8_t)cc, (uint8_t)val};
    return io->send(p);
}

void link_resend(void) { memset(told, 0xFF, sizeof told); }

void link_init(const struct link_io *i, uint32_t u)
{
    io = i;
    unit = u;
    sx_n = -1;
    have_app = just_heard = answer = false;
    memset(meter, 0xFF, sizeof meter);
    memset(coarse, 64, sizeof coarse);
    link_resend();
}

static void control(int ch, int cc, int val)
{
    int s;
    if (ch == 0 && cc == CC_PEDAL) {
        west_pedal(val >= 64);
        return;
    }
    if (ch == 0 && cc == CC_ALL_OFF) {
        west_pedal(0);
        west_go(0);
        return;
    }
    for (s = 0; s < NS && (cc_of(s) != cc || ch_of(s) != ch); s++)
        ;
    if (s == NS)
        return;
    if (s == S_PATCH) {
        io->patch(val);                  /* (one that isn't there: not taken) */
    } else if (s == S_KEPT) {
        return;
    } else if (s == S_WAVE) {
        west_wave(val);                  /* (out of range: not taken) */
    } else if (s == S_CHORD) {
        west_chord(val);
    } else if (s == S_ROOT) {
        west_root(val - west_root_now());
    } else if (s == S_VOLUME) {
        (void)io->volume((val * 20 + 63) / 127);
    } else if (s == S_GOING) {
        if ((val >= 64) != west_going() && west_get(W_SELF) >= 0.005f)
            west_go(val >= 64);
    } else if (s == S_FILTER) {
        west_filter(val);
    } else if (s < S_FILTER) {
        if ((val >= 64) != (west_voice_on(s - S_ON) != 0))
            west_track(s - S_ON);
    } else if (s < S_VFILTER) {
        west_voice_wave(s - S_VWAVE, val - 1);   /* (0: the unit's) */
    } else if (s < S_NOTE) {
        west_voice_filter(s - S_VFILTER, val - 1);
    } else if (s < S_SET) {
        west_note(s - S_NOTE, val ? val : -1);
    } else {
        west_set(s - S_SET, !middle(s - S_SET) ? (float)val * (1.0f / 127.0f) : val == 127 ? 1.0f : (float)val * (1.0f / 128.0f));
        io->moved(s - S_SET);
    }
    /* the app knows what it sent; if it was not taken as sent, the next turn tells it what is */
    told[s] = (int16_t)val;
}

static void upright(void)
{
    int s;
    memset(coarse, 64, sizeof coarse);
    west_bend(0.0f);
    for (s = 0; s < W_NSET; s++)
        west_lean(s, 0.0f);
}

/* a push on a setting, from where its fader has it, in two halves (16384 steps): the high one alone takes the low as 0,
 * as MIDI has it. A voice's timbre goes from the unit's by twice its setting, so a push on it is halved: the same push
 * does the same to a voice as to the unit */
static void lean(int ch, int cc, int val)
{
    int s, k, fine = cc >= CC_DEEP + FINE && cc < CC_PAGES + FINE + W_VOICE;
    int own = ch != LEAN_CH;
    if (cc == CC_ALL_OFF && !own) {
        upright();
        return;
    }
    if (fine)
        cc -= FINE;
    if (own) {
        for (k = 0; k < WEST_NOWN && OWN_CC[k] != cc; k++)
            ;
        if (k == WEST_NOWN)
            return;
        s = W_OWN + WEST_NOWN * (ch - LEAN_VOICE_CH) + k;
    } else if (cc >= CC_PAGES && cc < CC_PAGES + W_VOICE) {
        s = cc - CC_PAGES;
    } else if (cc >= CC_DEEP && cc < CC_DEEP + W_ATTACK - W_DEEP) {
        s = W_DEEP + cc - CC_DEEP;
    } else if (cc >= CC_OWN && cc < CC_OWN + 4 * WEST_NV) {
        s = W_VOICE + cc - CC_OWN;
    } else {
        return;
    }
    if (!fine)
        coarse[s] = (uint8_t)val;
    west_lean(s, (float)(coarse[s] * 128 + (fine ? val : 0) - 8192) * (own ? 0.5f / 8192.0f : 1.0f / 8192.0f));
}

static void sysex(uint8_t b)
{
    if (b == 0xF0u)
        sx_n = 0;
    if (sx_n < 0)
        return;
    if (sx_n == (int)sizeof sx) {
        sx_n = -1;
        return;
    }
    sx[sx_n++] = b;
    if (b != 0xF7u)
        return;
    if (sx_n == 5 && sx[1] == 0x7Du && sx[2] == 0x51u) {
        if (sx[3] == 0x01u) {            /* HELLO: who are you, and everything you have */
            answer = just_heard = true;
            upright();
            link_resend();
        } else if (sx[3] == 0x03u) {     /* HERE: still here */
            just_heard = true;
        } else if (sx[3] == 0x04u) {     /* WHERE: show yourself */
            io->show();
        }
    }
    if (sx_n == 6 && sx[1] == 0x7Du && sx[2] == 0x51u) {
        if (sx[3] == 0x05u && sx[4] < 4u)
            io->keep(sx[4], LINK_KEEP);
        else if (sx[3] == 0x06u && sx[4] < 4u)
            io->keep(sx[4], LINK_FORGET);
        else if (sx[3] == 0x06u && sx[4] == 0x7Fu)
            io->keep(0, LINK_RESET);
    }
    sx_n = -1;
}

/* keys. On a voice's channel (11 to 14), its own: sounding while held. On 1 to 6, the unit shares them out itself
 * (west_key) */
static void key(int ch, int note, int vel)       /* vel 0: let go */
{
    int v = ch - VOICE_CH;
    if (ch < LEAN_VOICE_CH) {
        if (vel)
            west_key(note, (float)vel * (1.0f / 127.0f));
        else
            west_key_up(note);
        return;
    }
    if (v < 0 || v >= WEST_NV)
        return;
    if (vel) {
        west_note(v, note);
        if (west_note_now(v) == note)    /* (else it is out of range) */
            west_strike(v, (float)vel * (1.0f / 127.0f));
    } else if (west_note_now(v) == note && west_voice_on(v)) {
        west_track(v);
    }
}

void link_packet(const uint8_t p[4])
{
    int i, n = 0;
    switch (p[0] & 0x0Fu) {
    case 0x08: case 0x09:
        if ((p[1] & 0xE0u) == 0x80u && p[2] < 128u && p[3] < 128u)
            key(p[1] & 0x0F, p[2], p[1] & 0x10u ? p[3] : 0);
        return;
    case 0x0E:                           /* the pitch wheel, on the keys' channels */
        if ((p[1] & 0xF0u) == 0xE0u && (p[1] & 0x0Fu) < LEAN_VOICE_CH && p[2] < 128u && p[3] < 128u)
            west_bend((float)(p[2] + 128 * p[3] - 8192) * (1.0f / 8192.0f));
        return;
    case 0x0B:
        if ((p[1] & 0xF0u) != 0xB0u || (p[1] & 0x0Fu) == METER_CH || p[2] > 127u || p[3] > 127u)
            return;
        n = p[1] & 0x0F;
        if (n == LEAN_CH || (n >= LEAN_VOICE_CH && n < VOICE_CH))
            lean(n, p[2], p[3]);
        else
            control(n < LEAN_VOICE_CH ? 0 : n, p[2], p[3]);   /* (a controller on any of the first six: the unit) */
        return;
    case 0x04: case 0x07: n = 3; break;
    case 0x05: n = p[1] == 0xF7u ? 1 : 0; break;
    case 0x06: n = 2; break;
    default: return;
    }
    for (i = 1; i <= n; i++)
        sysex(p[i]);
}

bool link_app(uint32_t now) { return have_app && now - heard < APP_MS; }

/* I AM: F0 7D 51 02, the link's version, the unit's number in five sevens (the top first), F7 */
static bool i_am(void)
{
    static int at;                       /* (resumed where there was no more room) */
    uint8_t m[12] = {0xF0, 0x7D, 0x51, 0x02, LINK_VERSION, (uint8_t)(unit >> 28), (uint8_t)((unit >> 21) & 127u),
                     (uint8_t)((unit >> 14) & 127u), (uint8_t)((unit >> 7) & 127u), (uint8_t)(unit & 127u), 0xF7, 0};
    for (; at < 11; at += 3) {
        int left = 11 - at;
        uint8_t p[4] = {(uint8_t)(left > 3 ? 0x04 : 0x04 + left), m[at], left > 1 ? m[at + 1] : 0, left > 2 ? m[at + 2] : 0};
        if (!io->send(p))
            return false;
    }
    at = 0;
    return true;
}

void link_run(uint32_t now)
{
    int s, n = 0;
    if (just_heard) {
        just_heard = false;
        have_app = true;
        heard = now;
    }
    if (have_app && now - heard >= APP_MS) {   /* gone: what it was leaning on stands up again */
        have_app = false;
        upright();
    }
    if (answer) {
        if (!i_am())
            return;
        answer = false;
    }
    for (s = 0; s < NS && n < PER_RUN; s++) {
        int v = value_of(s);
        if (v == told[s])
            continue;
        if (!say(ch_of(s), cc_of(s), v))
            return;
        told[s] = (int16_t)v;
        n++;
    }
    /* the meters, 20 a second, to an app only: how open each gate is, the output's peak, the pings */
    if (link_app(now) && now - metered >= METER_MS) {
        metered = now;
        for (s = 0; s < 6; s++) {
            int v = seven(s < 4 ? west_voice_level(s) : s == 4 ? west_peak() : west_ping_level());
            if (v != meter[s] && say(METER_CH, CC_PAGES + s, v))
                meter[s] = (uint8_t)v;
        }
    }
}
