/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See params.h. */
#include "params.h"

#include <math.h>
#include <stdio.h>

#define U IN_UNIT
#define V IN_VOICE
const Param param[NPARAM] = {
    {"SOUND", CC_PATCH, K_SOUND, U},      {"CHORD", CC_CHORD, K_CHORD, U},
    {"ROOT", CC_ROOT, K_ROOT, U},         {"VOLUME", CC_VOLUME, K_LEVEL, U},
    {"WAVE", CC_WAVE, K_WAVE, U | V},     {"FOLD", CC_FOLD, K_TIMBRE, U | V},
    {"FM", CC_FM, K_TIMBRE, U | V},       {"CUTOFF", CC_CUTOFF, K_TIMBRE, U | V},
    {"RESONANCE", CC_RESONANCE, K_TIMBRE, U | V}, {"SYMMETRY", CC_SYMMETRY, K_TIMBRE, U | V},
    {"MORPH", CC_MORPH, K_TIMBRE, U | V}, {"FEEDBACK", CC_FEEDBACK, K_TIMBRE, U | V},
    {"CROSS", CC_CROSS, K_TIMBRE, U | V}, {"DRIVE", CC_DRIVE, K_TIMBRE, U | V},
    {"FINE", CC_FINE, K_TIMBRE, U | V},   {"FOLD MOVE", CC_FOLDMOVE, K_TIMBRE, U | V},
    {"GATE", CC_GATE, K_TIMBRE, U | V},   {"VOICE", CC_ON, K_ON, V},
    {"LEVEL", CC_LEVEL, K_LEVEL, V},      {"FM RATIO", CC_RATIO, K_RATIO, V},
    {"OCTAVE", CC_OCTAVE, K_OCTAVE, V},   {"PAN", CC_PAN, K_PAN, V},
    {"NOTE", CC_NOTE, K_NOTE, V},         {"SLOPES", CC_SLOPES, K_LEVEL, U},
    {"PACE", CC_PACE, K_LEVEL, U},        {"DRIFT", CC_DRIFT, K_LEVEL, U},
    {"EBB", CC_EBB, K_LEVEL, U},          {"PINGS", CC_PINGS, K_LEVEL, U},
    {"LOW CUT", CC_LOWCUT, K_LEVEL, U},   {"HIGH CUT", CC_HIGHCUT, K_LEVEL, U},
    {"FILTER", CC_FILTER, K_FILTER, U | V}, {"ATTACK", CC_ATTACK, K_TIME, U},
    {"DECAY", CC_DECAY, K_TIME, U},       {"SUSTAIN", CC_SUSTAIN, K_LEVEL, U},
    {"RELEASE", CC_RELEASE, K_TIME, U},   {"VELOCITY", CC_VELOCITY, K_LEVEL, U},
    {"KEYS", CC_KEYS, K_KEYS, U},         {"VOICES", CC_VOICES, K_VOICES, U},
    {"GLIDE", CC_GLIDE, K_LEVEL, U},      {"DETUNE", CC_DETUNE, K_LEVEL, U},
    {"PLAY", CC_KEYS, K_PLAY, U},         {"SELF", CC_SELF, K_SELF, U},
    {"RANGE", CC_RANGE, K_LEVEL, U},      {"LENGTH", CC_LENGTH, K_LENGTH, U},
    {"SCALE", CC_SCALE, K_SCALE, U},
};
const char *const patch_name[8] = {"SINE", "FOLD", "HOLLOW", "REED", "GLASS", "BRASS", "TIDAL", "GROWL"};
const uint8_t how_cc[NHOW] = {CC_ATTACK, CC_DECAY, CC_SUSTAIN, CC_RELEASE, CC_VELOCITY, CC_GLIDE, CC_VOICES, CC_KEYS};
const How how[NPLAY] = {          /* (a time: 4 ms at 0, twice as long every 11) */
    {"DRONE", {96, 96, 127, 107, 64, 0, 0, 0}},       /* 1.5 s in, 3 s out */
    {"PLUCK", {0, 75, 0, 70, 100, 0, 0, 127}},        /* at once, 0.4 s and gone */
    {"KEYS", {3, 92, 50, 67, 90, 0, 0, 127}},         /* falls over a second to a third, 0.25 s out */
    {"BRASS", {44, 75, 95, 63, 70, 0, 0, 127}},       /* 60 ms in, stays up, 0.2 s out */
    {"PAD", {81, 96, 110, 101, 40, 0, 0, 127}},       /* 0.6 s in, 2 s out */
    {"ORGAN", {11, 64, 127, 37, 0, 0, 0, 127}},       /* on and off, every key alike */
    {"LEAD", {5, 92, 100, 55, 60, 28, 64, 127}},      /* one voice, sliding from key to key */
    {"UNISON", {8, 92, 100, 64, 60, 20, 127, 127}},   /* the same with all four on a note */
};
static const char *const RATIO[8] = {"1/2", "1", "3/2", "2", "5/2", "3", "4", "5"};
static const char *const WAVE[4] = {"SINE", "TRIANGLE", "SQUARE", "SAW"};
static const char *const FILTER[8] = {"LOW", "SOFT LOW", "BAND", "WIDE BAND", "SOFT HIGH", "HIGH", "NOTCH", "PHASE"};
static const char *const SCALE[8] = {"THE CHORD", "PENTATONIC", "MINOR PENTA", "MAJOR", "MINOR", "DORIAN", "LYDIAN", "HIRAJOSHI"};
static const char *const CHORD[4] = {"FIFTHS", "MINOR", "HARMONIC", "SUS"};

int param_at(int p, int col, int *bank, int *cc)
{
    const Param *q = &param[p];
    if (!(q->in & (col ? IN_VOICE : IN_UNIT)))
        return 0;
    *cc = q->cc;
    *bank = 0;
    if (col)
        switch (q->kind) {
        case K_ON: *cc += col - 1; break;
        case K_LEVEL: case K_RATIO: case K_OCTAVE: case K_PAN: *cc += 4 * (col - 1); break;
        default: *bank = col;
        }
    return 1;
}

int param_get(int u, int p, int col)
{
    int b, c, k, i;
    if (param[p].kind == K_PLAY && !col) {
        for (k = 0; k < NPLAY; k++) {
            for (i = 0; i < NHOW && (units_get(u, 0, how_cc[i]) == how[k].set[i] || (i < NHOW - 1 && units_get(u, 0, how_cc[i]) < 0)); i++) {}   /* (older firmware hasn't them all) */
            if (i == NHOW)
                return k;
        }
        k = units_get(u, 0, CC_KEYS);
        return k < 0 ? -1 : k < 64 ? PLAY_MINE_DRONE : PLAY_MINE;
    }
    return param_at(p, col, &b, &c) ? units_get(u, b, c) : -1;
}

void param_play(int u, int k)
{
    int i;
    if (units_get(u, 0, CC_KEYS) < 0)       /* (firmware from before the envelopes) */
        return;
    if (units_get(u, 0, CC_KEYS) < 64 && k != PLAY_DRONE)
        for (i = 0; i < NVOICE; i++)        /* a synth is silent till it is played */
            units_set(u, 0, CC_ON + i, 0);
    for (i = 0; i < NHOW; i++)
        units_set(u, 0, how_cc[i], how[k].set[i]);
}

static int clip(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int voices(int v) { return v < 43 ? 0 : v < 85 ? 1 : 2; }
static int scale(int v) { return v * 8 / 127 > 7 ? 7 : v * 8 / 127; }
static int octave(int v) { return v < 43 ? 0 : v < 85 ? 1 : 2; }

void param_step(int u, int p, int col, int d, int big)
{
    int b, c, v, k = param[p].kind;
    if (k == K_PLAY && !col) {
        if ((v = param_get(u, p, 0)) >= 0)
            param_play(u, v >= NPLAY ? (d > 0 ? PLAY_KEYS : PLAY_DRONE) : (v + d + NPLAY) % NPLAY);
        return;
    }
    if (!param_at(p, col, &b, &c) || (v = units_get(u, b, c)) < 0)
        return;
    switch (k) {
    case K_WAVE: v = col ? (v + d + 5) % 5 : (v + d + 4) % 4; break;
    case K_FILTER: v = col ? (v + d + 9) % 9 : (v + d + 8) % 8; break;
    case K_KEYS: v = d > 0 ? 127 : 0; break;
    case K_VOICES: v = clip(voices(v) + d, 0, 2) * 64; v = v > 127 ? 127 : v; break;
    case K_CHORD: v = (v + d + 4) % 4; break;
    case K_SCALE: v = (scale(v) + d + 8) % 8 * 16 + 8; break;
    case K_ROOT: v = clip(v + d, 26, 62); break;
    case K_ON: v = d > 0 ? 127 : 0; break;
    case K_RATIO: v = clip(v / 16 + d, 0, 7) * 16 + 8; break;
    case K_OCTAVE: v = clip(octave(v) + d, 0, 2) * 64; v = v > 127 ? 127 : v; break;
    case K_NOTE: v = v == 0 ? (d > 0 ? 48 : 0) : v + d < 12 ? 0 : clip(v + d, 12, 96); break;
    case K_SOUND: {               /* the patches, then the slots that have something */
        int kept = units_get(u, 0, CC_KEPT);
        do
            v = (v + d + 12) % 12;
        while (v >= 8 && !(kept > 0 && kept >> (v - 8) & 1));
        break;
    }
    default: v = clip(v + d * (big ? 4 : 1), 0, 127);
    }
    units_set(u, b, c, v);
}

void param_plain(int u, int p, int col)
{
    int b, c, v = 0;
    if (!param_at(p, col, &b, &c))
        return;
    if (param[p].kind == K_PLAY) {
        param_play(u, PLAY_DRONE);
        return;
    }
    switch (param[p].kind) {
    case K_SOUND: case K_CHORD: case K_WAVE: case K_FILTER: case K_NOTE: break;
    case K_ON: return;
    case K_KEYS: case K_VOICES: case K_SELF: case K_SCALE: break;
    case K_LENGTH: v = 89; break;
    case K_TIME: v = p == PR_RELEASE ? 107 : 96; break;
    case K_ROOT: v = 38; break;
    case K_RATIO: v = 24; break;
    case K_OCTAVE: case K_PAN: v = 64; break;
    default:
        v = col && param[p].kind == K_TIMBRE ? 64 : p == PR_CUTOFF ? 127 : p == PR_GATE ? 64 : 0;
        if (p == PR_LEVEL)
            v = 95;
        if (p == PR_RANGE)
            v = 42;
        if (p == PR_DETUNE)
            v = 44;
        if (p == PR_SUSTAIN || p == PR_VELOCITY)
            v = p == PR_SUSTAIN ? 127 : 64;
        if (p == PR_VOLUME)
            return;
    }
    units_set(u, b, c, v);
}

static void note_text(int v, char *out, int n)
{
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    snprintf(out, (size_t)n, "%s%d", N[v % 12], v / 12 - 1);
}

void param_value_text(int p, int col, int v, char *out, int n)
{
    out[0] = 0;
    if (v < 0)
        return;
    switch (param[p].kind) {
    case K_WAVE: snprintf(out, (size_t)n, "%s", col ? (v ? WAVE[(v - 1) & 3] : "=") : WAVE[v & 3]); break;
    case K_FILTER: snprintf(out, (size_t)n, "%s", col ? (v ? FILTER[(v - 1) & 7] : "=") : FILTER[v & 7]); break;
    case K_KEYS: snprintf(out, (size_t)n, v >= 64 ? "WHILE HELD" : "STAY"); break;
    case K_VOICES: snprintf(out, (size_t)n, "%s", voices(v) == 0 ? "POLY" : voices(v) == 1 ? "MONO" : "UNISON"); break;
    case K_PLAY: snprintf(out, (size_t)n, "%s", v < NPLAY ? how[v].name : v == PLAY_MINE ? "MY SYNTH" : "MY DRONE"); break;
    case K_TIME: {                /* as the firmware has it: 4 ms to 10 s */
        float s = 0.004f * exp2f(11.312f * (float)v / 127.0f);
        if (s < 0.9995f)
            snprintf(out, (size_t)n, "%d ms", (int)(s * 1000.0f + 0.5f));
        else
            snprintf(out, (size_t)n, "%.1f s", (double)s);
        break;
    }
    case K_SELF: {                /* a note every so often */
        float s = 42.0f * exp2f(-6.644f * (float)v / 127.0f);
        if (!v)
            snprintf(out, (size_t)n, "OFF");
        else if (s >= 1.0f)
            snprintf(out, (size_t)n, s >= 9.95f ? "%.0f s APART" : "%.1f s APART", (double)s);
        else
            snprintf(out, (size_t)n, "%.1f A SECOND", (double)(1.0f / s));
        break;
    }
    case K_LENGTH: v > 124 ? snprintf(out, (size_t)n, "THEY STAY") : snprintf(out, (size_t)n, "%d", v); break;
    case K_SCALE: snprintf(out, (size_t)n, "%s", SCALE[scale(v)]); break;
    case K_CHORD: snprintf(out, (size_t)n, "%s", CHORD[v & 3]); break;
    case K_ROOT: note_text(v, out, n); break;
    case K_ON: snprintf(out, (size_t)n, v >= 64 ? "ON" : "OFF"); break;
    case K_RATIO: snprintf(out, (size_t)n, "%s", RATIO[v / 16]); break;
    case K_OCTAVE: snprintf(out, (size_t)n, "%s", octave(v) == 0 ? "-1" : octave(v) == 1 ? "0" : "+1"); break;
    case K_PAN:
        if (v > 62 && v < 66)
            snprintf(out, (size_t)n, "MID");
        else
            snprintf(out, (size_t)n, "%c%d", v < 64 ? 'L' : 'R', v < 64 ? 64 - v : v - 64);
        break;
    case K_NOTE:
        if (v)
            note_text(v, out, n);
        else
            snprintf(out, (size_t)n, "CHORD");
        break;
    case K_SOUND:
        if (v < 8)
            snprintf(out, (size_t)n, "%s", patch_name[v]);
        else
            snprintf(out, (size_t)n, "SLOT %d", v - 7);
        break;
    default:
        if (col && param[p].kind == K_TIMBRE)
            v == 64 ? snprintf(out, (size_t)n, "=") : snprintf(out, (size_t)n, "%+d", v - 64);
        else
            snprintf(out, (size_t)n, "%d", v);
    }
}
void param_text(int u, int p, int col, char *out, int n) { param_value_text(p, col, param_get(u, p, col), out, n); }

int cc_leans(int bank, int cc)
{
    if (!bank)
        return (cc >= CC_MORPH && cc <= CC_GATE) || (cc >= CC_FOLD && cc <= CC_HIGHCUT);
    return (cc >= CC_MORPH && cc <= CC_GATE) || (cc >= CC_FOLD && cc <= CC_RESONANCE) || cc == CC_SYMMETRY;
}
const char *cc_name(int cc)
{
    int i;
    for (i = 0; i < NPARAM; i++)
        if (param[i].cc == cc && cc < 32 && cc > 11)
            return param[i].name;
    return "-";
}
