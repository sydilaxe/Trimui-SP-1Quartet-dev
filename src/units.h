/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The SP-1s: finding them among the MIDI ports, telling them apart, and what each one has. The messages are Quartet's
 * (docs/link.md in SP-1-Quartet-dev). No device code: the app gives the ports. Main thread only. */
#pragma once
#include <stdint.h>

#define NU 4                      /* the units the app plays */
#define NVOICE 4
#define MAXPORT 16
#define BANKS (1 + NVOICE)        /* 0 the unit's own numbers, 1..4 a voice's timbre, waveform and note */

/* control changes */
enum { CC_SELF = 3, CC_GLIDE = 5, CC_VOLUME = 7, CC_RANGE = 9, CC_MORPH = 12, CC_FEEDBACK, CC_CROSS, CC_DRIVE, CC_FINE, CC_FOLDMOVE, CC_GATE,
       CC_FOLD = 20, CC_FM, CC_CUTOFF, CC_RESONANCE, CC_SLOPES, CC_PACE, CC_DRIFT, CC_SYMMETRY,
       CC_EBB, CC_PINGS, CC_LOWCUT, CC_HIGHCUT, CC_ON = 80, CC_FILTER = 84, CC_WAVE, CC_CHORD, CC_PATCH, CC_KEPT, CC_ROOT, CC_NOTE,
       CC_SUSTAIN = 70, CC_RELEASE = 72, CC_ATTACK, CC_DECAY = 75, CC_VELOCITY, CC_KEYS, CC_VOICES, CC_GOING, CC_DETUNE = 94, CC_LEVEL = 102, CC_RATIO, CC_OCTAVE, CC_PAN, CC_LENGTH = 118, CC_SCALE };

typedef struct {
    int (*count)(void);                              /* MIDI ports now */
    int (*name)(int port, char *out, int n);
    int (*send)(int port, const uint8_t *b, int n);  /* one whole message */
    /* a message from a port that is no SP-1: a keyboard. st as MIDI has it, channel and all */
    void (*other)(uint8_t st, uint8_t d1, uint8_t d2);
} UnitsIo;

typedef struct {
    uint32_t id;                  /* its chip's number; 0: nobody has had this place */
    int port;                     /* -1: not here now */
    int version;
    int16_t val[BANKS][128];      /* what it has; -1 not heard */
    uint8_t meter[6];             /* the voices' gates, the peak, the pings */
    uint32_t touched;             /* when a hand on the SP-1 last moved something (ms), 0 never */
    int touched_bank, touched_cc;
    float lean[BANKS][128];       /* as last sent */
    int bend;                     /* the same */
    uint32_t settled;             /* its first flood of numbers is over by then: later ones are a hand's */
    uint32_t asked;               /* when we last set something: its answers are not a hand's */
} Unit;

extern Unit unit[NU];

void units_init(const UnitsIo *io);
void units_rx(int port, const uint8_t *b, int n);    /* bytes as they came */
void units_tick(uint32_t now);                       /* ports come and gone, who is there, staying in touch */
int units_here(int u);
int units_count(void);
int units_ready(int u);                              /* and all it has has been heard */
int units_keyboard_gone(void);                       /* has one been unplugged? (once) */
int units_spare(void);                               /* SP-1s beyond the four: left alone */
int units_get(int u, int bank, int cc);              /* 0..127, or -1 */
int units_newer(int cc);                             /* a number that older firmware doesn't have */
void units_set(int u, int bank, int cc, int v);
extern void (*units_hand)(int u, int bank, int cc);    /* told of each units_set that changed something */
void units_lean(int u, int bank, int cc, float by);  /* -1..1 from its setting; sent if it moved */
void units_note(int u, int v, int note, int vel);    /* a voice's own note struck, 1..127; 0: let go */
void units_key(int u, int note, int vel);            /* a key for the unit to share out itself (MONO, UNISON); 0: let go */
void units_bend(int u, int by);                      /* its pitch, -8192..8191: two semitones each way */
void units_keep(int u, int slot);                    /* its sound now into its slot 0..3, through power off */
void units_forget(int u, int slot);                  /* a slot emptied; -1: all, and its first patch (the reset) */
void units_show(int u);                              /* its lights flash */
void units_swap(int a, int b);                       /* two places changed over */
void units_place(int u, uint32_t id);                /* from the saved file, before the first tick */
