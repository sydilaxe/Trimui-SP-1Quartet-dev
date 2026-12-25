/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Playing the units: the sticks, a movement held or looped, the macros, and a keyboard's keys, knobs, pad and pads.
 * All of it leans on the units' settings (units_lean), so the SP-1s' faders go on setting them underneath. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "units.h"

#define NMACRO 4
#define NTARGET 4
#define TICK_MS 20
#define LOOP_MAX 3000             /* a minute */
#define NLAYER 8

enum { L_ALL, L_HALVES, L_PLACE, L_VOICES, NLAYOUT };      /* what the sticks play */
enum { KEYS_SPREAD, KEYS_STACK, KEYS_ZONES, KEYS_ONE, NKEYS };
enum { M_IDLE, M_REC, M_LOOP, M_OVER };

typedef struct { const char *name; int x, y; } Pair;       /* control changes; 128 + m: macro m */
#define NPAIR 10
extern const Pair pair[NPAIR];
extern const char *const layout_name[NLAYOUT], *const keys_name[NKEYS];

typedef struct { int cc, unit, voice, amount; } Target;    /* cc 0: none; unit 0 all, 1..4; voice 0 the unit's, 1..4;
                                                            * amount -100..100 % */
typedef struct { char name[12]; Target to[NTARGET]; float value; } Macro;

/* what a MIDI controller's knobs and pads do. Learned, not assumed: move one, it's this one */
enum { B_MACRO1, B_MACRO2, B_MACRO3, B_MACRO4, B_FOLD, B_FM, B_CUTOFF, B_RESONANCE, B_XY_X, B_XY_Y,
       B_PAD1, B_PAD2, B_PAD3, B_PAD4, B_ONOFF, B_HOLD, B_MOTION, B_CHORD, NBIND };
extern const char *const bind_name[NBIND];
typedef struct { uint8_t st, num; } Bind;                  /* st 0: none; else the status byte, 0xBn or 0x9n */

typedef struct {
    int layout, pair[2], range, glide;                     /* range, glide: 0..2 */
    int keys;
    Macro macro[NMACRO];
    Bind bind[NBIND];
    /* now */
    float stick[2][2];                                     /* x, y as they are */
    int full;                                              /* F1 */
    int held;
    int motion, loop_n, loop_at, layers;                   /* the loop: its length, where it is, what is laid over it */
    int learn;                                             /* the binding waiting for a knob or pad, -1 none */
    int taken;                                             /* the right stick is the scenes' */
    int chosen;                                            /* the unit KEYS_ONE plays */
    float out[2][2];                                       /* what the sticks and the loop do now, for the screen */
} Play;
extern Play play;

void play_init(void);
void play_tick(void);                                      /* every TICK_MS */
void play_hold(void);                                      /* the movement stays as it is; again: lets go */
/* the sticks' movement: record, loop, then add a layer to the loop, and loop on. Held down: stop, all of it gone. Each layer
 * moves what the sticks moved when it was made */
void play_motion(int down);
int play_motion_undo(void);                                /* the last layer off; 0 if there was none */
void play_midi(uint8_t st, uint8_t d1, uint8_t d2);        /* from a keyboard */
void play_onoff(int u);                                    /* every voice off, or back on; -1: all units */
void play_keys_off(void);
void play_let_go(void);                                    /* the notes that only sound while held (the keyboard has gone) */
void play_swap(int a, int b);                              /* two units changed places */
void play_save(FILE *f);
void play_load(const char *key, const char *rest);
float play_now(int u, int bank, int cc);                   /* the lean there, -1..1 */
extern void (*play_chord)(void);                           /* the pad that steps the chord */
