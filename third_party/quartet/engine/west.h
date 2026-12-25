/* SPDX-License-Identifier: MIT */
/* Quartet's sound: four west-coast drone voices for one SP-1, made to be several SP-1s at once.
 *
 * Each voice (one per TRACK button) is one signal path, in the manner of the west-coast instruments:
 *   a complex oscillator   a plain waveform, phase-modulated by a sine at a simple ratio (FM, RATIO)
 *   a wavefolder           sin(k x + s): FOLD is k, SYMMETRY is s; at 0 it is out of the path
 *   a filter               four poles, 24 dB an octave, resonant up to singing by itself (CUTOFF, RESONANCE), after the
 *                          low-pass of the Curtis CEM3372, from its datasheet's diagram and figures: docs/filter.md
 *   a gate                 loudness and cutoff opening and closing together, slowly, as a low-pass gate does
 *   a slope                a slow rise and fall of its own on the gate, the filter and the folder (SLOPES, PACE)
 * and over them PINGS, a sine struck through a gate now and then at random, on the notes held.
 *
 * Pure on purpose: with FOLD, FM and DRIFT down a voice is its waveform and nothing else, tuned in just intonation.
 * No noise, no effects, no limiting below the knee.
 *
 * Several units: west_unit gives each its own drift, slopes and tuning offset, so the same firmware on four SP-1s
 * never moves as one. No sync, no roles: any unit goes anywhere.
 *
 * Threads: the main loop calls everything but west_render, which runs on the audio thread. */
#pragma once
#include <stdint.h>

#define WEST_NV 4                        /* voices */
#define WEST_BLOCK 256u                  /* west_render's frames are a multiple of this (48 kHz: 5.3 ms) */
#define WEST_PAGES 6
#define WEST_LAYERS (WEST_PAGES + 2 * WEST_NV)   /* four faders each: the pages, each voice's own, each voice's timbre */
#define WEST_NCHORD 4
#define WEST_NWAVE 4
#define WEST_NPATCH 8
#define WEST_NOWN 12
#define WEST_NOTE_LO 12                  /* a voice's own note, C0 */
#define WEST_NOTE_HI 96                  /* C7 */
#define WEST_ROOT_LO 26                  /* D1 */
#define WEST_ROOT_HI 62                  /* D4 */

/* the faders' settings, layer by layer, 0..1 each */
enum {
    W_FOLD, W_FM, W_CUTOFF, W_RESONANCE,        /* page 1, TONE */
    W_SLOPES, W_PACE, W_DRIFT, W_SYMMETRY,      /* page 2, MOTION */
    W_EBB, W_PINGS, W_LOWCUT, W_HIGHCUT,        /* page 3, LOOP: for a feedback mixer */
    W_VOICE,                                    /* then each voice's own (TRACK n held): W_VOICE + 4 n + V_ */
    W_OWN = W_VOICE + 4 * WEST_NV,              /* and its own timbre: W_OWN + WEST_NOWN n + T_ */
    W_DEEP = W_OWN + WEST_NOWN * WEST_NV,
    W_MORPH = W_DEEP, W_FEEDBACK, W_CROSS, W_DRIVE,         /* page 4, DEEP */
    W_FINE, W_FOLDMOVE, W_GATE,                             /* from an app only */
    W_ATTACK, W_DECAY, W_SUSTAIN, W_RELEASE,                /* page 5, PLAY */
    W_VELOCITY, W_KEYS,
    W_GLIDE, W_VOICES, W_DETUNE,
    W_SELF, W_RANGE, W_LENGTH, W_SCALE,         /* page 6, SELF: it plays by itself */
    W_NSET
};
/* MORPH     the waveform on towards the next ones: sine, triangle, square, saw, round again
 * FEEDBACK  the FM's modulator bending itself: brighter, then rough (heard with some FM)
 * CROSS     each voice bends the next one's phase, the last the first's
 * DRIVE     into the filter's overload
 * FINE      the FM's ratio a little off its whole number: beating, then clang
 * FOLDMOVE  the slope opening the folder, whatever SLOPES does
 * GATE      what a closing voice loses: 0 loudness only, 0.5 both, 1 mostly brightness
 * ATTACK, DECAY, RELEASE  4 ms to 10 s (to two thirds of the way); they start as a drone's swell, 1.5 s in and 3 s out
 * SUSTAIN   where DECAY goes to; at the bottom a note is only struck
 * VELOCITY  how much softer, and through the gate duller, a key played softly is: 0 not at all, 1 by 24 dB
 * KEYS      below the middle a key's note stays until it is pressed again, above it sounds while held
 * GLIDE     how slowly a sounding voice slides to a new note: 0 as quick as its ATTACK lets it, 1 in seconds
 * VOICES    what a key plays, in thirds: POLY a voice of its own; MONO always voice 1, sliding between keys held together,
 *           and back; UNISON the same with all four on one note
 * DETUNE    how far apart UNISON's four are: to 35 cents each way
 * SELF      how often it strikes a note of its own choosing: 0 never, then every 40 s or so, to 0.4 s at the top
 * RANGE     how far up from the root it goes: one octave to four
 * LENGTH    how long such a note stays, to the time between them: from a seventh to four; at the top till its voice is wanted
 * SCALE     what it chooses from, in eighths: the CHORD, or a scale on the root (WEST_NSCALE) */
#define WEST_NSCALE 8                    /* CHORD, PENTATONIC, MINOR PENTATONIC, MAJOR, MINOR, DORIAN, LYDIAN, HIRAJOSHI */
enum { VOICES_POLY, VOICES_MONO, VOICES_UNISON };
/* a voice's own timbre: how far from the unit's it is, 0.5 not at all, 0 and 1 all the way down and up */
enum { T_FOLD, T_FM, T_CUTOFF, T_RESONANCE, T_SYMMETRY, T_MORPH, T_FEEDBACK, T_CROSS, T_DRIVE, T_FINE, T_FOLDMOVE, T_GATE };
enum { V_LEVEL, V_RATIO, V_OCTAVE, V_PAN };
enum { WAVE_SINE, WAVE_TRIANGLE, WAVE_SQUARE, WAVE_SAW };

void west_unit(uint32_t id);             /* which SP-1 this is, before west_init: any number; the same one always
                                          * plays the same */
void west_init(void);                    /* silent, every setting at its start */

int west_fader(int layer, int k);         /* the setting on fader k, 0..3 */
float west_detent(int s, float x);       /* a fader's place as its setting takes it: a voice's timbre rests in the middle */

float west_get(int s);
void west_set(int s, float x);
void west_lean(int s, float by);         /* pushes a setting from where its fader has it, -1..1, 0 not at all: west_get
                                          * and the fader don't see it, so both can move at once */
float west_leaning(int s);
void west_track(int v);                  /* voice v on (it swells in, at full velocity) or off (it fades) */
void west_strike(int v, float vel);      /* voice v on, its envelope from the start again; vel 0..1 */
int west_voice_on(int v);
void west_play(void);                    /* everything off (remembered), or back on (at first: all four) */
void west_go(int on);                    /* the same, but which */
int west_going(void);                    /* is it playing by itself? (SELF up, and not stopped by PLAY) */
void west_tick(uint32_t ms);             /* each turn of the main loop, the time: SELF's notes. A voice put on by hand or by a
                                          * key is left alone; those sounding when SELF is raised are its own */
void west_chord(int c);                  /* 0 FIFTHS, 1 MINOR, 2 HARMONIC, 3 SUS */
int west_chord_now(void);
void west_root(int d);                   /* the root up (+) or down (-) d semitones */
void west_note(int v, int note);         /* voice v's own note (MIDI's number), in tune with the root; -1: the chord's. A
                                          * chord chosen puts every voice back in it */
int west_note_now(int v);
void west_key(int note, float vel);      /* a key pressed, vel 0..1: a free voice takes it, or the one that has had its own
                                          * the longest. The same key again lets it go (KEYS down) or strikes it again */
void west_key_up(int note);              /* a key let go: nothing unless KEYS is up */
void west_bend(float x);                 /* every voice's pitch, -1..1: two semitones each way */
int west_voices_now(void);               /* VOICES_ */
void west_pedal(int down);               /* down: keys let go sound on until it is up */
void west_plain(void);                   /* the filter LOW, the envelope a drone's swell, KEYS down, POLY, SELF off: what patches leave alone */
int west_root_now(void);                 /* its MIDI note */
void west_wave(int w);                   /* the voices' waveform, WAVE_ */
int west_wave_now(void);
void west_voice_wave(int v, int w);       /* voice v's own waveform, WAVE_, or -1: the unit's */
int west_voice_wave_now(int v);
/* the filter's kind: LOW, SOFT LOW, BAND, WIDE BAND, SOFT HIGH, HIGH, NOTCH, PHASE */
#define WEST_NFILTER 8
void west_filter(int k);
int west_filter_now(void);
void west_voice_filter(int v, int k);    /* voice v's own, or -1: the unit's */
int west_voice_filter_now(int v);
void west_patch(int i);                  /* a starting point for pages 1 and 2, the FM ratios and the waveform,
                                          * every voice's timbre the unit's again; wraps */
int west_patch_now(void);
const char *west_patch_name(int i);

/* the whole sound, to keep and to bring back: every setting, the chord, root, waveforms, filters and notes (not leans). Brought
 * back, the voices sounding stay on; with none, PLAY starts the ones that were */
#define WEST_SOUND 211u
uint32_t west_keep(uint8_t *b);          /* its length, WEST_SOUND */
int west_bring(const uint8_t *b, uint32_t n);   /* 0: not a sound of ours, nothing changed */

void west_render(float *l, float *r, uint32_t n);

/* for the lights and the status line (any thread; a block old) */
float west_voice_level(int v);           /* how open the voice's gate is, 0..1 */
float west_ping_level(void);
float west_peak(void);                   /* the output's recent peak, 0..1 */
