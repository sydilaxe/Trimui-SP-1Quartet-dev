/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What a sound is made of: each setting's name, where it lives, and how it steps and reads. */
#pragma once
#include "units.h"

enum { K_LEVEL, K_TIMBRE, K_WAVE, K_FILTER, K_CHORD, K_ROOT, K_SOUND, K_ON, K_RATIO, K_OCTAVE, K_PAN, K_NOTE, K_TIME, K_KEYS, K_VOICES, K_PLAY, K_SELF, K_LENGTH, K_SCALE };
enum { IN_UNIT = 1, IN_VOICE = 2 };
typedef struct {
    const char *name;
    uint8_t cc, kind, in;
} Param;

enum { PR_SOUND, PR_CHORD, PR_ROOT, PR_VOLUME, PR_WAVE, PR_FOLD, PR_FM, PR_CUTOFF, PR_RESONANCE, PR_SYMMETRY, PR_MORPH,
       PR_FEEDBACK, PR_CROSS, PR_DRIVE, PR_FINE, PR_FOLDMOVE, PR_GATE, PR_ON, PR_LEVEL, PR_RATIO, PR_OCTAVE, PR_PAN, PR_NOTE,
       PR_SLOPES, PR_PACE, PR_DRIFT, PR_EBB, PR_PINGS, PR_LOWCUT, PR_HIGHCUT, PR_FILTER,
       PR_ATTACK, PR_DECAY, PR_SUSTAIN, PR_RELEASE, PR_VELOCITY, PR_KEYS, PR_VOICES, PR_GLIDE, PR_DETUNE, PR_PLAY,
       PR_SELF, PR_RANGE, PR_LENGTH, PR_SCALE, NPARAM };
extern const Param param[NPARAM];
extern const char *const patch_name[8];

/* how a unit is played: as a drone (slow, notes stay), or as a synth's voices with one of these envelopes, sounding while
 * a key is held. It is no setting of its own, but what the envelope, VELOCITY, KEYS, GLIDE and VOICES are together */
enum { PLAY_DRONE, PLAY_PLUCK, PLAY_KEYS, PLAY_BRASS, PLAY_PAD, PLAY_ORGAN, PLAY_LEAD, PLAY_UNISON, NPLAY, PLAY_MINE = NPLAY, PLAY_MINE_DRONE };
#define NHOW 8                    /* (the last is KEYS) */
typedef struct { const char *name; uint8_t set[NHOW]; } How;
extern const How how[NPLAY];
extern const uint8_t how_cc[NHOW];
void param_play(int u, int k);

/* col: 0 the unit, 1..4 its voices. 0 if the setting has nothing there */
int param_at(int p, int col, int *bank, int *cc);
int param_get(int u, int p, int col);                       /* -1: nothing there, or not known */
void param_step(int u, int p, int col, int dir, int big);   /* up or down one, or big */
void param_plain(int u, int p, int col);                    /* back to where it does nothing */
void param_text(int u, int p, int col, char *out, int n);
void param_value_text(int p, int col, int v, char *out, int n);
/* can a stick lean on it there? (every CC from 12 to 31 has a fine lean on the unit; a voice has its timbre's) */
int cc_leans(int bank, int cc);
const char *cc_name(int cc);
