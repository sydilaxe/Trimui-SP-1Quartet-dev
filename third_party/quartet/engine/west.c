/* SPDX-License-Identifier: MIT */
/* Quartet's sound (west.h). 48 kHz throughout; libm only at the block rate. */
#include <math.h>
#include <stddef.h>
#include "west.h"

#define FS 48000.0f
#define N WEST_BLOCK
#define NV WEST_NV
#define NP 3                             /* pings at once */
#define BT ((float)N / FS)               /* a block, seconds */
#define PI 3.14159265f
#define INL static inline __attribute__((always_inline))

INL float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
INL float u7(uint8_t x) { return (float)x * 0.01f; }
static uint32_t rnd(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
static float rndf(uint32_t *s) { return (float)(int32_t)rnd(s) * (1.0f / 2147483648.0f); }   /* -1..1 */
static float tau(float seconds) { return 1.0f - expf(-BT / seconds); }    /* a one-pole's step a block */
/* a time's fader: 4 ms .. 10 s, 96/127 of the way 1.5 s and 107/127 3 s, the drone's swell */
#define DRONE_IN (96.0f / 127.0f)
#define DRONE_OUT (107.0f / 127.0f)
static float seconds(float x) { return 0.004f * exp2f(11.3120f * x); }

/* -------------------------------------------------------------- waveforms --- */
/* one turn of 1024 and a guard; the bright waveforms are summed from their harmonics, four times over, so each
 * pitch gets as many as fit under 20 kHz or so */
#define TBITS 10
#define TN (1u << TBITS)
#define NBAND 4
static float tsine[TN + 1u];
static float twave[3][NBAND][TN + 1u];
static const uint8_t HARM[NBAND] = {120, 48, 18, 9};
static const float BAND_TO[NBAND - 1] = {165.0f, 415.0f, 1100.0f};   /* Hz: up to here, this many harmonics */

INL float look(const float *t, uint32_t ph)
{
    uint32_t i = ph >> (32 - TBITS);
    float f = (float)((ph >> 8) & 0x3FFFu) * (1.0f / 16384.0f);
    return t[i] + f * (t[i + 1] - t[i]);
}
/* the sine of x turns, |x| < 128 */
INL float sint(float x) { return look(tsine, (uint32_t)(int32_t)(x * 16777216.0f) << 8); }

static void tables(void)
{
    static int made;
    uint32_t i, k, w, b;
    if (made)
        return;
    for (i = 0; i <= TN; i++)
        tsine[i] = sinf(2.0f * PI * (float)(i & (TN - 1u)) / (float)TN);
    for (w = 0; w < 3; w++)
        for (b = 0; b < NBAND; b++) {
            float *t = twave[w][b], top = 0.0f;
            for (i = 0; i <= TN; i++)
                t[i] = 0.0f;
            for (k = 1; k <= HARM[b]; k++) {
                float a, x = PI * (float)k / (float)(HARM[b] + 1u);
                if (w < 2u && !(k & 1u))
                    continue;
                a = w == 0u ? ((k & 2u) ? -1.0f : 1.0f) / (float)(k * k) : 1.0f / (float)k;
                if (w > 0u)
                    a *= sinf(x) / x;    /* (Lanczos: no ringing at the edges) */
                for (i = 0; i <= TN; i++)
                    t[i] += a * tsine[(i * k) & (TN - 1u)];
            }
            for (i = 0; i <= TN; i++)
                top = __builtin_fabsf(t[i]) > top ? __builtin_fabsf(t[i]) : top;
            for (i = 0; i <= TN; i++)
                t[i] /= top;
        }
    made = 1;
}
/* as loud as the sine */
static const float WAVE_GAIN[WEST_NWAVE] = {1.0f, 1.15f, 0.62f, 0.95f};
static const float *wave_table(int w, float hz)
{
    int b = hz < BAND_TO[0] ? 0 : hz < BAND_TO[1] ? 1 : hz < BAND_TO[2] ? 2 : 3;
    return w == WAVE_SINE ? tsine : twave[w - 1][b];
}

/* --------------------------------------------------------------- settings --- */
/* the chords, in just intonation: whole-number ratios to the root, so held notes lock instead of beating */
static const float CHORD[WEST_NCHORD][NV] = {
    {1.0f, 1.5f, 2.0f, 3.0f},            /* FIFTHS */
    {1.0f, 1.5f, 2.4f, 3.6f},            /* MINOR: 1, 3/2, 12/5, 18/5 */
    {1.0f, 1.5f, 2.5f, 3.5f},            /* HARMONIC: 2:3:5:7, the seventh harmonic's own seventh */
    {1.0f, 1.5f, 2.25f, 2.6666667f},     /* SUS: 1, 3/2, 9/4, 8/3 */
};
static const float RATIO[8] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f};
static const struct {
    const char *name;
    uint8_t wave, set[8], ratio;         /* FOLD FM CUTOFF RESONANCE, SLOPES PACE DRIFT SYMMETRY; every voice's
                                          * RATIO; in hundredths */
} PATCH[WEST_NPATCH] = {
    {"SINE",   WAVE_SINE,     { 0,  0, 100,  0,  40, 35, 30,  0}, 18},
    {"FOLD",   WAVE_SINE,     {45,  0,  80, 10,  60, 35, 30,  0}, 18},
    {"HOLLOW", WAVE_TRIANGLE, {12, 15,  60, 45,  45, 30, 35,  0}, 43},
    {"REED",   WAVE_SINE,     {30, 45,  70, 20,  50, 40, 30, 60}, 18},
    {"GLASS",  WAVE_SINE,     { 5, 60,  90,  0,  65, 45, 40,  0}, 80},
    {"BRASS",  WAVE_SAW,      { 0,  0,  45, 30,  75, 30, 45,  0}, 18},
    {"TIDAL",  WAVE_SINE,     {70, 25,  60, 50, 100, 25, 40, 30},  5},
    {"GROWL",  WAVE_SQUARE,   {20, 50,  38, 65,  60, 50, 50, 40},  5},
};

static struct {
    float set[W_NSET], lean[W_NSET];
    int chord, root, wave, patch, own_wave[NV], note[NV], filter, own_filter[NV];
    uint32_t since[NV], turn;            /* when each voice was given its note */
    uint8_t on, kept, pedal, waits;      /* waits: voices whose key is up, for the pedal */
    uint8_t held[8], nheld;              /* MONO and UNISON: the keys down, the newest last */
    uint8_t mine, going;                 /* SELF: the voices it put on; not stopped */
    int step;                            /* where in the scale it was last */
    float due, left[NV];                 /* the next note, in notes; how long each still has, seconds; 0: till wanted */
    uint32_t seed, ms;
} st;
/* what the render reads, each a word: set by the main loop, taken at a block's start */
static volatile float c_set[W_NSET] /* the setting and its lean */, c_hz[NV];
static volatile uint32_t c_on, c_hit[NV];     /* c_hit counts a voice's strikes */
static volatile float c_vel[NV], c_bend = 1.0f;
static volatile int c_wave[NV], c_filter[NV];

/* ----------------------------------------------------------------- voices --- */
typedef struct {
    uint32_t pc, pm;                     /* the principal's and the modulator's phases */
    float hz, ou, slope;                 /* its pitch (gliding), its wander, its slope's turn */
    struct {                             /* two waveforms at once: sine or square, triangle or saw */
        const float *tab, *next;         /* the table; the one it is fading to */
        float gnow, gnext, xf;
    } o[2];
    float mix;                           /* how much of the second */
    float fb, m1, m2, cross, drive;      /* the modulator's feedback and last two; CROSS; DRIVE */
    float env, gate, lev;                /* the envelope, the gate with everything on it, the velocity's part */
    uint32_t hit;
    int rising;                          /* in its attack */
    float idx, k, s, wet, al, ar;        /* where the last block's ramps ended */
    float G, G4, res, q, z[4];           /* the filter: its coefficients, its four poles */
    int mode, turning;                   /* its kind; blocks left of a change of it */
    float tap[5], comp;                  /* how much it takes of its way in and each pole; KIND's comp, gliding */
    float ratio;                         /* the FM's, gliding */
} voice_t;
static voice_t vo[NV];
typedef struct {
    int on;
    uint32_t ph, pm, dp;
    float c, kc, gl, gr;
} ping_t;
static ping_t pg[NP];

static float P[W_NSET];                  /* the settings, gliding */
static float bend = 1.0f, stacked;       /* the bend, easing; how much of UNISON's turning down there is */
static float ebb_ph, ebb_g, ping_wait;
static float dcl, dcr, peak;
static float sent[NV][N];                /* what each voice bends the next with */
static volatile float v_gate[NV], v_ping, v_peak;

static uint32_t unit_id, rng;
static float un_tune, un_pace[NV + 1], un_side;

void west_unit(uint32_t id) { unit_id = id; }

static void unit_init(void)
{
    static const float APART[NV] = {1.0f, 0.83f, 1.19f, 1.37f};
    uint32_t h = unit_id ^ 0x9E3779B9u, i;
    h ^= h >> 16;                        /* (MurmurHash3's finalizer: near numbers, far apart) */
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    rng = h ? h : 1u;
    un_tune = 6.0f * rndf(&rng);         /* cents, at DRIFT's middle and over */
    un_side = rndf(&rng) < 0.0f ? -1.0f : 1.0f;
    for (i = 0; i < NV; i++)
        un_pace[i] = APART[i] * (1.0f + 0.2f * rndf(&rng));
    un_pace[NV] = 1.0f + 0.25f * rndf(&rng);
}

/* the two cuts: a state-variable filter (Butterworth, trapezoidal), faded in over the fader's first twentieth. Its
 * numbers slide over a block when they move: in steps they would be heard */
typedef struct { float s[4], c[6]; int on; } cut_t;
INL void cut_run(float *s, float *c, const float *dc, const int moves, float *l, float *r)
{
    float a1 = c[0], a2 = c[1], a3 = c[2], d = c[3], b = c[4], w = c[5], l1 = s[0], l2 = s[1], r1 = s[2], r2 = s[3];
    uint32_t i;
    for (i = 0; i < N; i++) {
        float x = l[i], v3 = x - l2, v1 = a1 * l1 + a2 * v3, v2 = l2 + a2 * l1 + a3 * v3;
        l1 = 2.0f * v1 - l1;
        l2 = 2.0f * v2 - l2;
        l[i] = d * x + b * v1 + w * v2;
        x = r[i];
        v3 = x - r2;
        v1 = a1 * r1 + a2 * v3;
        v2 = r2 + a2 * r1 + a3 * v3;
        r1 = 2.0f * v1 - r1;
        r2 = 2.0f * v2 - r2;
        r[i] = d * x + b * v1 + w * v2;
        if (moves) {
            a1 += dc[0];
            a2 += dc[1];
            a3 += dc[2];
            d += dc[3];
            b += dc[4];
            w += dc[5];
        }
    }
    s[0] = l1;
    s[1] = l2;
    s[2] = r1;
    s[3] = r2;
}
static cut_t hp, lp;
static void cut(cut_t *f, float amt, float hz, int high, float *l, float *r)
{
    float g = tanf(PI * hz / FS), wet = clampf(amt * 20.0f, 0.0f, 1.0f), to[6], dc[6];
    int i, moves = 0;
    if (amt <= 0.0f && !f->on)
        return;
    to[0] = 1.0f / (1.0f + g * (g + 1.41421356f));
    to[1] = g * to[0];
    to[2] = g * to[1];
    to[3] = high ? 1.0f : 1.0f - wet;
    to[4] = high ? -1.41421356f * wet : 0.0f;
    to[5] = high ? -wet : wet;
    if (!f->on) {                        /* from out of the path: nothing of it yet */
        for (i = 0; i < 4; i++)
            f->s[i] = 0.0f;
        for (i = 0; i < 6; i++)
            f->c[i] = i < 3 ? to[i] : i == 3 ? 1.0f : 0.0f;
    }
    for (i = 0; i < 6; i++) {
        dc[i] = (to[i] - f->c[i]) * (1.0f / (float)N);
        moves |= dc[i] != 0.0f;
    }
    if (moves)
        cut_run(f->s, f->c, dc, 1, l, r);
    else
        cut_run(f->s, f->c, dc, 0, l, r);
    for (i = 0; i < 6; i++)
        f->c[i] = to[i];
    f->on = amt > 0.0f;                  /* (its last block takes it back out) */
}

/* a voice's own steps: OCTAVE's -1, 0, +1 and RATIO's eight */
static float oct(int n)
{
    float x = c_set[W_VOICE + 4 * n + V_OCTAVE];
    return x < 0.3333f ? 0.5f : x < 0.6667f ? 1.0f : 2.0f;
}
static float ratio(int n) { return RATIO[(int)clampf(c_set[W_VOICE + 4 * n + V_RATIO] * 8.0f, 0.0f, 7.0f)]; }

/* the filter, after the CEM3372's block diagram and figures (docs/filter.md). Its overloads are differential pairs', tanh:
 * the mixer's, at the way in, */
INL float pair(float x)
{
    const float q = x * x;               /* (tanh within 0.01 to 2.2; the waveforms and DRIVE stay inside that) */
    return x * (1.0f + q * (-0.284298f + q * (0.057817f + q * -0.0047515f)));
}
/* and the resonance amplifier's. How much of its input that has, to the mixer's: 23 (its 22k into 1k) over 35 (the
 * mixer's gain) */
#define RES_SIZE (23.0f / 35.0f)

/* what voice n has of a timbre setting: the unit's, and its own distance from it */
static const uint8_t OF[WEST_NOWN] = {W_FOLD, W_FM, W_CUTOFF, W_RESONANCE, W_SYMMETRY, W_MORPH, W_FEEDBACK, W_CROSS, W_DRIVE,
                                      W_FINE, W_FOLDMOVE, W_GATE};
static float has(int n, int t) { return clampf(P[OF[t]] + (2.0f * P[W_OWN + WEST_NOWN * n + t] - 1.0f), 0.0f, 1.0f); }

/* the waveforms in a ring, sine, triangle, square, saw: where one is, as two tables and how much of the second */
static float ring(float at, int *even, int *odd)
{
    int k = (int)at;
    float f = at - (float)k;
    k &= 3;
    *even = k == 1 || k == 2 ? WAVE_SQUARE : WAVE_SINE;
    *odd = k < 2 ? WAVE_TRIANGLE : WAVE_SAW;
    return k & 1 ? 1.0f - f : f;
}

/* a voice's block in three passes over buf, each with few enough things to carry that the M4 keeps them in registers:
 * the oscillators, the folder (in voice), the filter and the gate. tone's flags are constants where it is called, so
 * what a voice doesn't use isn't there */
static float buf[N], pace;               /* PACE as a stretch of time, 1 .. 1/30 */
typedef struct {
    uint32_t pc, pm, dc, dm;
    float idx, didx, mix, dmix, fb, dfb, cross, dcross, dxf, m1, m2;
} osc_t;
INL void tone(voice_t *v, osc_t *o, const float *prev, const int first, const int second, const int fades, const int bends,
              const int crosses)
{
    uint32_t i, pc = o->pc, pm = o->pm;
    const uint32_t dc = o->dc, dm = o->dm;
    const float didx = o->didx, dmix = o->dmix, dfb = o->dfb, dcross = o->dcross, dxf = o->dxf;
    float vi = o->idx, vm = o->mix, vf = o->fb, vc = o->cross, m1 = o->m1, m2 = o->m2, xf0 = v->o[0].xf, xf1 = v->o[1].xf;
    const int fade0 = fades && v->o[0].tab != v->o[0].next, fade1 = fades && v->o[1].tab != v->o[1].next;
    const float *a = v->o[0].tab, *an = v->o[0].next, *b = v->o[1].tab, *bn = v->o[1].next;
    const float ga = v->o[0].gnow, gan = v->o[0].gnext, gb = v->o[1].gnow, gbn = v->o[1].gnext;
    for (i = 0; i < N; i++) {
        uint32_t ph = pc;
        float x = 0.0f, y, m;
        if (bends) {
            m = look(tsine, pm + (uint32_t)(int32_t)(vf * (m1 + m2)));
            m2 = m1;
            m1 = m;
            vf += dfb;
        } else {
            m = look(tsine, pm);
        }
        if (crosses) {
            ph += (uint32_t)(int32_t)(vc * prev[i]);
            vc += dcross;
        }
        ph += (uint32_t)(int32_t)(vi * m);
        pc += dc;
        pm += dm;
        vi += didx;
        if (first) {
            x = look(a, ph) * ga;
            if (fade0) {
                x += (look(an, ph) * gan - x) * xf0;
                xf0 += dxf;
            }
        }
        if (second) {
            y = look(b, ph) * gb;
            if (fade1) {
                y += (look(bn, ph) * gbn - y) * xf1;
                xf1 += dxf;
            }
            x = first ? x + (y - x) * vm : y;
            vm += dmix;
        }
        buf[i] = x;
    }
    if (fade0)
        v->o[0].xf = xf0;
    if (fade1)
        v->o[1].xf = xf1;
    o->pc = pc;
    o->pm = pm;
    o->m1 = m1;
    o->m2 = m2;
}

/* the filter's kinds, as the Oberheim Xpander gets them from this chip: its way in and its four poles, added up. comp:
 * the way in grows with resonance (that is what keeps the lows level), so a kind that lets the highs by is turned down
 * by 1 / (1 + comp * resonance) */
static const struct { float tap[5], comp; } KIND[WEST_NFILTER] = {
    {{0, 0, 0, 0, 1}, 0.0f},          /* LOW: 24 dB an octave */
    {{0, 0, 1, 0, 0}, 0.15f},         /* SOFT LOW: 12 */
    {{0, 0, 4, -8, 4}, 0.75f},        /* BAND: 12 each side */
    {{0, 2, -2, 0, 0}, 0.4f},         /* WIDE BAND: 6 each side */
    {{1, -2, 1, 0, 0}, 0.8f},         /* SOFT HIGH: 12 */
    {{1, -4, 6, -4, 1}, 0.8f},        /* HIGH: 24 */
    {{1, -2, 2, 0, 0}, 0.5f},         /* NOTCH */
    {{1, -4, 12, -16, 8}, 0.5f},      /* PHASE: four all-pass stages against the dry: two notches */
};
#define TURNING 8                        /* blocks a change of kind takes, some 40 ms */
#define TURN WEST_NFILTER

/* four trapezoidal poles; the resonance amplifier takes the difference between what goes in and what comes out, so the
 * passband stays as loud as resonance rises; the loop solved at once, with the amplifier's bend as it was a sample ago
 * (tanh u / u as (15 + uu) / (15 + 6uu)); out by the gate and the place */
INL void poles(voice_t *v, const int kind, float dG, float dres, float ddrive, float dal, float dar, float *l, float *r)
{
    float vG = v->G, vres = v->res, vd = v->drive, gl = v->al, gr = v->ar, q = v->q;
    float t0 = v->tap[0], t1 = v->tap[1], t2 = v->tap[2], t3 = v->tap[3], t4 = v->tap[4];
    const float each = kind == TURN ? 1.0f / (float)(N * v->turning) : 0.0f, *to = KIND[v->mode].tap;
    const float d0 = (to[0] - t0) * each, d1 = (to[1] - t1) * each, d2 = (to[2] - t2) * each, d3 = (to[3] - t3) * each,
                d4 = (to[4] - t4) * each;
    float a = v->G4, da = v->G + dG * (float)N;
    float z1 = v->z[0], z2 = v->z[1], z3 = v->z[2], z4 = v->z[3];
    uint32_t i;
    da *= da;
    da = (da * da - a) * (1.0f / (float)N);
    for (i = 0; i < N; i++) {
        float x = pair(buf[i] * vd), h, t, n, d, w, y1, y2, y3;
        vG += dG;
        vres += dres;
        h = 1.0f - vG;
        a += da;
        n = vres * (15.0f + q);
        d = 15.0f + 6.0f * q;
        t = (x - a * x - h * (((vG * z1 + z2) * vG + z3) * vG + z4)) / (d + a * n);
        x += n * t;
        q = d * t * (1.0f / RES_SIZE);
        q = q * q;
        vd += ddrive;
        w = x;
        t = vG * (x - z1);
        y1 = t + z1;
        z1 = y1 + t;
        t = vG * (y1 - z2);
        y2 = t + z2;
        z2 = y2 + t;
        t = vG * (y2 - z3);
        y3 = t + z3;
        z3 = y3 + t;
        t = vG * (y3 - z4);
        x = t + z4;
        z4 = x + t;
        switch (kind) {                  /* (KIND's sums, worked out: a constant here) */
        case 0: break;
        case 1: x = y2; break;
        case 2: x = 4.0f * (y2 - y3 - y3 + x); break;
        case 3: x = 2.0f * (y1 - y2); break;
        case 4: x = w - y1 - y1 + y2; break;
        case 5: x = w + x - 4.0f * (y1 + y3) + 6.0f * y2; break;
        case 6: x = w + 2.0f * (y2 - y1); break;
        case 7: x = w - 4.0f * y1 + 12.0f * y2 - 16.0f * y3 + 8.0f * x; break;
        default:
            x = t0 * w + t1 * y1 + t2 * y2 + t3 * y3 + t4 * x;
            t0 += d0;
            t1 += d1;
            t2 += d2;
            t3 += d3;
            t4 += d4;
        }
        buf[i] = x;
        gl += dal;
        gr += dar;
        l[i] += x * gl;
        r[i] += x * gr;
    }
    v->z[0] = z1;
    v->z[1] = z2;
    v->z[2] = z3;
    v->z[3] = z4;
    v->G4 = a;
    if (kind == TURN) {
        v->tap[0] = t0;
        v->tap[1] = t1;
        v->tap[2] = t2;
        v->tap[3] = t3;
        v->tap[4] = t4;
    }
    v->q = q;
}

static void voice(int n, uint32_t on, int wave, int kind, float *l, float *r)
{
    const float FOLD = has(n, T_FOLD), FM = has(n, T_FM), CUTOFF = has(n, T_CUTOFF);
    const float RESONANCE = has(n, T_RESONANCE), SYMMETRY = has(n, T_SYMMETRY);
    const float MORPH = has(n, T_MORPH), FEEDBACK = has(n, T_FEEDBACK), CROSS = has(n, T_CROSS), DRIVE = has(n, T_DRIVE);
    const float FINE = has(n, T_FINE), FOLDMOVE = has(n, T_FOLDMOVE), GATE = has(n, T_GATE);
    voice_t *v = &vo[n];
    const float step = 1.0f / (float)N;
    const float *own = &P[W_VOICE + 4 * n];
    float want = c_hz[n] * oct(n), f, c, sl, k, s, wet, idx, amp, pan, al, ar, G, res, g, want_r = ratio(n);
    float didx, dk, ds, dwet, dal, dar, dG, dres, dxf, mix, dmix, fb, dfb, cross, dcross, drive, ddrive, loud, slow;
    int want_w[2];
    const float *prev = sent[(n + NV - 1) % NV];
    float *mine = sent[n];
    uint32_t i, dc, dm, pc = v->pc, pm = v->pm;
    float len, lag, env;

    /* the envelope. What is slower than it by nature (the gate's lag, the glide to a new note) keeps up with a quick one */
    if (v->hit != c_hit[n]) {
        v->hit = c_hit[n];
        v->rising = 1;
    }
    len = seconds(P[!on ? W_RELEASE : v->rising ? W_ATTACK : W_DECAY]);
    v->env += ((!on ? 0.0f : v->rising ? 1.0f : P[W_SUSTAIN]) - v->env) * tau(len);
    if (v->env > 0.95f)
        v->rising = 0;
    lag = tau(clampf(0.3f * len, 0.004f, 0.06f));
    f = exp2f(-4.0f * P[W_VELOCITY] * (1.0f - c_vel[n]));
    v->lev = v->hz == 0.0f ? f : v->lev + (f - v->lev) * lag;
    if (!on && v->env < 0.0003f) {       /* gone: at rest until it is wanted */
        v->env = v->gate = v->al = v->ar = v->z[0] = v->z[1] = v->z[2] = v->z[3] = 0.0f;
        v->hz = 0.0f;
        v_gate[n] = 0.0f;
        for (i = 0; i < N; i++)
            mine[i] = 0.0f;
        return;
    }
    if (v->hz == 0.0f) {                 /* from rest: in tune at once */
        v->hz = want;
        v->mix = ring((float)wave + 3.0f * MORPH, &want_w[0], &want_w[1]);
        for (i = 0; i < 2; i++) {
            v->o[i].tab = v->o[i].next = wave_table(want_w[i], want);
            v->o[i].gnow = v->o[i].gnext = WAVE_GAIN[want_w[i]];
            v->o[i].xf = 0.0f;
        }
        v->ratio = want_r;
    }
    v->ratio += (want_r - v->ratio) * tau(0.05f);
    if (__builtin_fabsf(want_r - v->ratio) < 1e-4f)
        v->ratio = want_r;
    lag = 0.17f * seconds(P[W_ATTACK]);
    lag = tau(clampf(lag > P[W_GLIDE] * P[W_GLIDE] ? lag : P[W_GLIDE] * P[W_GLIDE], 0.004f, P[W_GLIDE] > 0.5f ? 1.0f : 0.25f));
    v->hz += (want - v->hz) * lag;
    if (__builtin_fabsf(v->hz - want) < 0.0005f * want * 0.01f)
        v->hz = want;

    /* DRIFT: a slow wander, and the unit's own tuning; both squared away to nothing at the bottom */
    v->ou += -v->ou * (BT / 9.0f) + 0.5f * sqrtf(2.0f * BT / 9.0f) * rndf(&rng) * 1.7320508f;
    f = v->hz * exp2f((P[W_DRIFT] * P[W_DRIFT] * 22.0f * v->ou + clampf(2.0f * P[W_DRIFT], 0.0f, 1.0f) * un_tune) *
                      (1.0f / 1200.0f)) * bend;

    /* the slope: up and down, 90 s .. 3 s a turn */
    v->slope += un_pace[n] * BT / (90.0f * pace);
    if (v->slope >= 1.0f)
        v->slope -= 1.0f;
    sl = 0.5f - 0.5f * cosf(2.0f * PI * v->slope);           /* 0 .. 1 .. 0 */

    /* the gate: one control for how loud and how bright, eased as a vactrol eases */
    env = v->env * v->lev;
    c = env * (1.0f - 0.85f * P[W_SLOPES] * (1.0f - sl));
    v->gate += (c - v->gate) * lag;
    c = v->gate;
    v_gate[n] = c;
    /* GATE: from the middle down the brightness is spared, from the middle up the loudness */
    slow = GATE < 0.5f ? 2.0f * GATE : 1.0f + 1.5f * (GATE - 0.5f);
    loud = GATE > 0.5f ? c + (env - c) * 2.0f * (GATE - 0.5f) : c;
    /* the filter: 40 Hz .. 18 kHz over the fader, following the notes by half, closing with the gate by up to four
     * octaves; near the top it is simply open. RESONANCE's top tenth sings */
    g = 40.0f * exp2f(8.8f * CUTOFF) * sqrtf(f * (1.0f / 110.0f)) * exp2f(-4.0f * slow * (1.0f - c) * (1.0f - 0.5f * CUTOFF));
    g = tanf(PI * clampf(g, 20.0f, 18000.0f) / FS);
    G = g / (1.0f + g);
    res = 4.4f * RESONANCE * (2.0f - RESONANCE) * (0.6f + 0.4f * RESONANCE);
    /* (no whistling where only tweeters and the mixer's feedback would hear it) */
    res *= 1.0f - 0.8f * clampf((CUTOFF - 0.8f) * 5.0f, 0.0f, 1.0f);

    /* the timbre: the slope works the folder too */
    k = clampf(FOLD * (1.0f - 0.6f * P[W_SLOPES] * (1.0f - sl)) + 0.7f * FOLDMOVE * sl, 0.0f, 1.0f);
    wet = clampf(k * 10.0f, 0.0f, 1.0f);
    k = (1.0f + 6.5f * k) * (1.0f / (2.0f * PI));            /* in turns: 1 .. 7.5 radians, two folds and more */
    s = SYMMETRY * 0.25f;
    idx = FM * FM * 3.0f * (1.0f - 0.5f * P[W_SLOPES] * (1.0f - sl)) * 683565275.576f;   /* 2^32 / 2 pi */
    drive = 0.25f * (1.0f + 6.5f * DRIVE * DRIVE);        /* the chip's mixer at 25 mV p.p. to 190 */
    amp = 0.92f * loud * own[V_LEVEL] * own[V_LEVEL];
    amp *= (1.0f - 0.15f * stacked) / (1.0f + 1.6f * DRIVE * DRIVE);
    if (kind != v->mode) {
        v->mode = kind;
        v->turning = TURNING;
    }
    v->comp += v->turning ? (KIND[kind].comp - v->comp) / (float)v->turning : KIND[kind].comp - v->comp;
    amp *= 1.0f / (1.0f + v->comp * res);
    fb = FEEDBACK * FEEDBACK * 0.55f * 683565275.576f;       /* to 1.1 radians, on the last two's sum */
    cross = CROSS * CROSS * 12.0f * 683565275.576f;          /* (what is sent is a quarter size) */
    pan = 0.25f * PI * (1.0f + un_side * (2.0f * own[V_PAN] - 1.0f));
    al = amp * cosf(pan);
    ar = amp * sinf(pan);

    /* a new waveform, or the same one for a new pitch: a crossfade of some 40 ms. MORPH and a waveform beside this one
     * move the mix instead, no faster */
    dxf = step * 0.125f;
    mix = ring((float)wave + 3.0f * MORPH, &want_w[0], &want_w[1]);
    for (i = 0; i < 2; i++)
        if ((i ? v->mix : 1.0f - v->mix) == 0.0f) {          /* (the one not heard: at once) */
            v->o[i].tab = v->o[i].next = wave_table(want_w[i], want);
            v->o[i].gnow = v->o[i].gnext = WAVE_GAIN[want_w[i]];
        } else if (v->o[i].tab == v->o[i].next && wave_table(want_w[i], want) != v->o[i].tab) {
            v->o[i].next = wave_table(want_w[i], want);
            v->o[i].gnext = WAVE_GAIN[want_w[i]];
            v->o[i].xf = 0.0f;
        }
    mix = v->mix + clampf(mix - v->mix, -0.125f, 0.125f);

    dc = (uint32_t)(f * (4294967296.0f / FS));
    dm = (uint32_t)(f * v->ratio * (1.0f + 0.06f * FINE * FINE) * (4294967296.0f / FS));
    didx = (idx - v->idx) * step;
    dk = (k - v->k) * step;
    ds = (s - v->s) * step;
    dwet = (wet - v->wet) * step;
    dal = (al - v->al) * step;
    dar = (ar - v->ar) * step;
    dG = (G - v->G) * step;
    dres = (res - v->res) * step;
    dmix = (mix - v->mix) * step;
    dfb = (fb - v->fb) * step;
    dcross = (cross - v->cross) * step;
    ddrive = (drive - v->drive) * step;
    {
        osc_t o = {pc, pm, dc, dm, v->idx, didx, v->mix, dmix, v->fb, dfb, v->cross, dcross, dxf, v->m1, v->m2};
        const int first = v->mix < 1.0f || mix < 1.0f, second = v->mix > 0.0f || mix > 0.0f;
        const int bends = v->fb > 0.0f || fb > 0.0f, crosses = v->cross > 0.0f || cross > 0.0f;
        const int fades = (first && v->o[0].tab != v->o[0].next) || (second && v->o[1].tab != v->o[1].next);
        if (fades)                       /* (now and then, for eight blocks) */
            tone(v, &o, prev, 1, 1, 1, 1, 1);
        else if (first && second)
            if (crosses)
                tone(v, &o, prev, 1, 1, 0, 1, 1);
            else
                tone(v, &o, prev, 1, 1, 0, 1, 0);
        else
            if (crosses)
                tone(v, &o, prev, first, second, 0, 1, 1);
            else if (bends)
                tone(v, &o, prev, first, second, 0, 1, 0);
            else
                tone(v, &o, prev, first, second, 0, 0, 0);
        pc = o.pc;
        pm = o.pm;
        v->m1 = o.m1;
        v->m2 = o.m2;
        if (v->wet > 0.0f || wet > 0.0f) {
            float vk = v->k, vs = v->s, vw = v->wet;
            for (i = 0; i < N; i++) {
                float x = buf[i];
                buf[i] = x + vw * (sint(vk * x + vs) - x);
                vk += dk;
                vs += ds;
                vw += dwet;
            }
        }
        switch (v->turning ? TURN : v->mode) {
#define A_KIND(k) case k: poles(v, k, dG, dres, ddrive, dal, dar, l, r); break;
        A_KIND(0) A_KIND(1) A_KIND(2) A_KIND(3) A_KIND(4) A_KIND(5) A_KIND(6) A_KIND(7) A_KIND(TURN)
        }
        if (v->turning && --v->turning == 0)
            for (i = 0; i < 5; i++)
                v->tap[i] = KIND[v->mode].tap[i];
        /* what bends the next voice, if it wants it: this one as it left the filter, as loud as its gate */
        {
            int m = (n + 1) % NV;
            if (has(m, T_CROSS) > 0.0f || vo[m].cross > 0.0f)
                for (i = 0; i < N; i++)
                    mine[i] = buf[i] * loud;
        }
    }
    v->pc = pc;
    v->pm = pm;
    v->idx = idx;
    v->k = k;
    v->s = s;
    v->wet = wet;
    v->al = al;
    v->ar = ar;
    v->G = G;
    v->res = res;
    v->mix = mix;
    v->fb = fb;
    v->cross = cross;
    v->drive = drive;
    for (i = 0; i < 2; i++)
        if (v->o[i].tab != v->o[i].next && v->o[i].xf >= 0.9999f) {
            v->o[i].tab = v->o[i].next;
            v->o[i].gnow = v->o[i].gnext;
        }
}

/* PINGS: from none, through a few a minute, to some five a second; on a held note, up to two octaves over it */
static void pings(uint32_t on, float *l, float *r)
{
    float d = P[W_PINGS], mean, top = 0.0f;
    uint32_t i, j, cnt = 0;
    if (d < 0.01f || !on) {
        ping_wait = -1.0f;
    } else {
        mean = 1.0f / (5.0f * d * d + 0.03f);
        if (ping_wait < 0.0f || ping_wait > 2.0f * mean)
            ping_wait = mean * (0.5f + 0.5f * rndf(&rng));
        ping_wait -= BT;
        if (ping_wait <= 0.0f) {
            ping_t *p = &pg[0];
            uint32_t pick;
            float hz = 0.0f, pan;
            ping_wait = mean * (1.0f + 0.8f * rndf(&rng));
            for (i = 0; i < NV; i++)
                cnt += (on >> i) & 1u;
            pick = rnd(&rng) % cnt;
            for (i = 0; i < NV; i++)
                if (((on >> i) & 1u) && pick-- == 0u)
                    hz = c_hz[i] * oct((int)i);
            hz *= (float)(1u << (rnd(&rng) % 3u));
            while (hz > 1800.0f)
                hz *= 0.5f;
            hz *= exp2f(clampf(2.0f * P[W_DRIFT], 0.0f, 1.0f) * un_tune * (1.0f / 1200.0f));
            for (i = 1; i < NP; i++)     /* a free one, or the quietest */
                if (pg[i].c < p->c)
                    p = &pg[i];
            if (p->c < 0.05f) {
                p->on = 1;
                p->ph = p->pm = 0u;
                p->dp = (uint32_t)(hz * (4294967296.0f / FS));
                p->c = 0.55f + 0.45f * __builtin_fabsf(rndf(&rng));
                p->kc = expf(-1.0f / (FS * (0.25f + 0.55f * __builtin_fabsf(rndf(&rng)))));
                pan = 0.25f * PI * (1.0f + 0.8f * rndf(&rng));
                p->gl = 0.3f * cosf(pan);
                p->gr = 0.3f * sinf(pan);
            }
        }
    }
    for (j = 0; j < NP; j++) {
        ping_t *p = &pg[j];
        float c = p->c, kc = p->kc, gl = p->gl, gr = p->gr;
        uint32_t ph = p->ph, pm = p->pm, dp = p->dp, dm = dp * 2u;
        if (!p->on)
            continue;
        for (i = 0; i < N; i++) {
            /* the sine starts at 0, so the strike has no click; its brightness dies before it does */
            float y = look(tsine, ph + (uint32_t)(int32_t)(c * c * 5.0e8f * look(tsine, pm))) * c * c;
            ph += dp;
            pm += dm;
            c *= kc;
            l[i] += y * gl;
            r[i] += y * gr;
        }
        p->ph = ph;
        p->pm = pm;
        p->c = c;
        if (c < 0.003f) {
            p->on = 0;
            p->c = 0.0f;
        }
        top = c > top ? c : top;
    }
    v_ping = top;
}

/* straight through up to 0.6, then bending toward 1: the drones stay pure, four full faders still never clip */
INL float knee(float x)
{
    float a = __builtin_fabsf(x), t;
    if (a <= 0.6f)
        return x;
    t = (a - 0.6f) * 2.5f;
    a = 0.6f + 0.4f * t / (1.0f + t);
    return x < 0.0f ? -a : a;
}

static void block(float *l, float *r)
{
    const float g = tau(0.05f), kdc = 2.0f * PI * 4.0f / FS;
    uint32_t i, on = c_on;
    int n;
    float e, de, eb;
    for (i = 0; i < W_NSET; i++) {
        P[i] += (c_set[i] - P[i]) * g;
        if (__builtin_fabsf(P[i] - c_set[i]) < 1e-4f)
            P[i] = c_set[i];
    }
    for (i = 0; i < N; i++)
        l[i] = r[i] = 0.0f;
    pace = powf(1.0f / 30.0f, P[W_PACE]);
    bend += (c_bend - bend) * tau(0.012f);
    if (__builtin_fabsf(bend - c_bend) < 1e-6f)
        bend = c_bend;
    stacked += ((c_set[W_VOICES] >= 0.6667f ? 1.0f : 0.0f) - stacked) * g;
    for (n = 0; n < NV; n++)
        voice(n, (on >> n) & 1u, c_wave[n], c_filter[n], l, r);
    pings(on, l, r);

    /* EBB: the whole sinks and comes back, three times slower than the slopes: what goes round in the mixer is left
     * alone for a while */
    ebb_ph += un_pace[NV] * BT / (270.0f * pace);
    if (ebb_ph >= 1.0f)
        ebb_ph -= 1.0f;
    eb = 1.0f - 0.86f * P[W_EBB] * (0.5f - 0.5f * cosf(2.0f * PI * ebb_ph));
    eb *= eb;
    e = ebb_g;
    de = (eb - e) * (1.0f / (float)N);
    ebb_g = eb;
    peak *= 0.97f;
    for (i = 0; i < N; i++) {            /* SYMMETRY's offset out, the limiter, EBB */
        float x = l[i], y = r[i], a;
        dcl += kdc * (x - dcl);
        dcr += kdc * (y - dcr);
        e += de;
        x = knee(x - dcl) * e;
        y = knee(y - dcr) * e;
        a = __builtin_fabsf(x) > __builtin_fabsf(y) ? __builtin_fabsf(x) : __builtin_fabsf(y);
        peak = a > peak ? a : peak;
        l[i] = x;
        r[i] = y;
    }
    if (peak < 1e-7f) {                  /* under the 24th bit: silence */
        peak = dcl = dcr = 0.0f;
        for (i = 0; i < N; i++)
            l[i] = r[i] = 0.0f;
    }
    v_peak = peak;
    cut(&hp, P[W_LOWCUT], 25.0f * exp2f(4.5849625f * P[W_LOWCUT]), 1, l, r);            /* 25 .. 600 Hz */
    cut(&lp, P[W_HIGHCUT], 16000.0f * exp2f(-5.6438562f * P[W_HIGHCUT]), 0, l, r);      /* 16 kHz .. 320 Hz */
}

void west_render(float *l, float *r, uint32_t n)
{
    uint32_t o;
    for (o = 0; o + N <= n; o += N)
        block(l + o, r + o);
}

/* -------------------------------------------------------------- the brain --- */
/* a key's pitch: just intonation from the root, so keys lock with the chord and each other */
static float in_tune(int note, float root_hz)
{
    static const float JUST[12] = {1.0f, 1.0666667f, 1.125f, 1.2f, 1.25f, 1.3333333f, 1.40625f, 1.5f, 1.6f, 1.6666667f, 1.8f, 1.875f};
    int d = note - st.root + 120;
    return root_hz * JUST[d % 12] * exp2f((float)(d / 12 - 10));
}
int west_voices_now(void) { return st.set[W_VOICES] < 0.3333f ? VOICES_POLY : st.set[W_VOICES] < 0.6667f ? VOICES_MONO : VOICES_UNISON; }
void west_bend(float x) { c_bend = exp2f(clampf(x, -1.0f, 1.0f) * (2.0f / 12.0f)); }
static void notes(void)
{
    static const float APART[NV] = {-0.31f, 1.0f, -1.0f, 0.43f};   /* (uneven: they don't beat as one) */
    int v;
    float hz = 440.0f * exp2f((float)(st.root - 69) * (1.0f / 12.0f));
    for (v = 0; v < NV; v++) {
        float f = st.note[v] < 0 ? hz * CHORD[st.chord][v] : in_tune(st.note[v], hz);
        if (st.note[v] >= 0 && west_voices_now() == VOICES_UNISON)
            f *= exp2f(APART[v] * st.set[W_DETUNE] * (35.0f / 1200.0f));
        c_hz[v] = f;
    }
}
void west_note(int v, int note)
{
    if (v < 0 || v >= NV || note > WEST_NOTE_HI || (note >= 0 && note < WEST_NOTE_LO))
        return;
    st.note[v] = note < 0 ? -1 : note;
    st.since[v] = ++st.turn;
    notes();
}
int west_note_now(int v) { return v >= 0 && v < NV ? st.note[v] : -1; }
/* MONO and UNISON: a key moves the sound to its note. Struck when it is the first one down, or if a note dies away by
 * itself; else it slides there, and back to the key still held when it is let go */
static int self(void) { return st.set[W_SELF] >= 0.005f; }
static unsigned crew(void) { return west_voices_now() == VOICES_UNISON ? (1u << NV) - 1u : 1u; }
static void all_to(int note)
{
    int v;
    for (v = 0; v < NV; v++)
        if (crew() >> v & 1u)
            west_note(v, note);
}
static int unhold(int note)              /* 1: it was the newest; 0: it wasn't; -1: it wasn't held */
{
    int i;
    for (i = 0; i < st.nheld && st.held[i] != note; i++)
        ;
    if (i == st.nheld)
        return -1;
    for (st.nheld--; i < st.nheld; i++)
        st.held[i] = st.held[i + 1];
    return i == st.nheld && st.held[i] == note;
}
static void one_key(int note, float vel)
{
    const int stay = st.set[W_KEYS] < 0.5f, struck = st.set[W_SUSTAIN] < 0.02f;
    const unsigned who = crew();
    int v, slide = !struck && (st.on & who) == who && (stay || st.nheld > 0);
    if (stay && slide && st.note[0] == note) {
        for (v = 0; v < NV; v++)
            if (st.on >> v & 1u)
                west_track(v);
        return;
    }
    if (!stay) {
        (void)unhold(note);
        if (st.nheld == sizeof st.held)
            (void)unhold(st.held[0]);
        st.held[st.nheld++] = (uint8_t)note;
    }
    all_to(note);
    for (v = 0; v < NV; v++)
        if (!(who >> v & 1u) && (st.on >> v & 1u))
            west_track(v);
        else if ((who >> v & 1u) && !slide)
            west_strike(v, vel);
}
void west_key(int note, float vel)
{
    int v, best = 0;
    uint32_t score = 0;
    if (note < WEST_NOTE_LO || note > WEST_NOTE_HI)
        return;
    if (west_voices_now() != VOICES_POLY) {
        one_key(note, vel);
        return;
    }
    for (v = 0; v < NV; v++)
        if ((st.on & ~st.mine) >> v & 1u && st.note[v] == note) {
            if (st.set[W_KEYS] >= 0.5f || st.set[W_SUSTAIN] < 0.02f)
                west_strike(v, vel);     /* (a note that dies away by itself has nothing to let go) */
            else
                west_track(v);
            return;
        }
    for (v = 0; v < NV; v++) {           /* the silent ones first, then the chord's and SELF's, then the oldest */
        uint32_t s = (st.on >> v & 1u ? st.note[v] < 0 || (st.mine >> v & 1u) ? 0x80000000u : 0x40000000u : 0xC0000000u) + (st.turn - st.since[v]);
        if (s > score)
            score = s, best = v;
    }
    west_note(best, note);
    west_strike(best, vel);
}
void west_key_up(int note)
{
    int v;
    if (st.set[W_KEYS] < 0.5f)
        return;
    v = unhold(note);
    if (v >= 0 && st.nheld) {
        if (v)
            all_to(st.held[st.nheld - 1]);
        return;
    }
    for (v = 0; v < NV; v++)
        if (((st.on & ~st.mine) >> v & 1u) && st.note[v] == note) {
            if (st.pedal)
                st.waits |= (uint8_t)(1u << v);
            else
                west_track(v);
        }
}
void west_pedal(int down)
{
    int v;
    st.pedal = down != 0;
    for (v = 0; v < NV && !down; v++)
        if (st.waits & st.on & 1u << v)
            west_track(v);
    if (!down)
        st.waits = 0;
}

/* ---- by itself */
static float chance(void)                /* 0..1, the main loop's own */
{
    return 0.5f + 0.5f * rndf(&st.seed);
}
static int self_note(void)
{
    static const struct { uint8_t n, at[7]; } CH[WEST_NCHORD] = {{2, {0, 7}}, {3, {0, 3, 7}}, {4, {0, 4, 7, 10}}, {4, {0, 2, 5, 7}}},
        SC[WEST_NSCALE - 1] = {{5, {0, 2, 4, 7, 9}}, {5, {0, 3, 5, 7, 10}}, {7, {0, 2, 4, 5, 7, 9, 11}}, {7, {0, 2, 3, 5, 7, 8, 10}},
                               {7, {0, 2, 3, 5, 7, 9, 10}}, {7, {0, 2, 4, 6, 7, 9, 11}}, {5, {0, 2, 3, 7, 8}}};
    const int k = (int)clampf(st.set[W_SCALE] * (float)WEST_NSCALE, 0.0f, (float)WEST_NSCALE - 1.0f);
    const uint8_t *at = k ? SC[k - 1].at : CH[st.chord].at;
    const int n = k ? SC[k - 1].n : CH[st.chord].n, top = (int)((float)n * (1.0f + 3.0f * st.set[W_RANGE]) + 0.5f);
    int tries, note = st.root, v;
    for (tries = 0; tries < 8; tries++) {
        /* mostly to a near step; now and then home, or anywhere */
        float c = chance();
        int to = c < 0.12f ? n * (int)(chance() * (float)(top / n)) : c < 0.27f ? (int)(chance() * (float)(top + 1)) :
                 st.step + (chance() < 0.5f ? -1 : 1) * (1 + (int)(chance() * 2.6f));
        to = to < 0 ? -to : to > top ? 2 * top - to : to;
        to = to < 0 ? 0 : to > top ? top : to;
        note = st.root + 12 * (to / n) + at[to % n];
        while (note > WEST_NOTE_HI)
            note -= 12;
        for (v = 0; v < NV && !((st.on >> v & 1u) && st.note[v] == note); v++)
            ;
        st.step = to;
        if (v == NV)                     /* (one not sounding already) */
            break;
    }
    return note;
}
void west_tick(uint32_t ms)
{
    const uint32_t d = ms - st.ms;
    const float dt = 0.001f * (float)(d > 200u ? 200u : d);
    const int one = west_voices_now() != VOICES_POLY;
    float mean, len, vel;
    int v, best = -1, note;
    uint32_t who, score = 0;
    st.ms = ms;
    if (!self() || !st.going)
        return;
    for (v = 0; v < NV; v++)
        if ((st.mine >> v & 1u) && st.left[v] > 0.0f && (st.left[v] -= dt) <= 0.0f)
            west_track(v);
    mean = 40.0f * exp2f(-6.644f * st.set[W_SELF]) * un_pace[NV];
    st.due -= dt / mean;
    if (st.due > 0.0f)
        return;
    st.due = 0.4f + 1.0f * chance() + (chance() < 0.15f ? 1.0f : 0.0f);
    if (one) {
        who = crew();
        if (st.nheld || (st.on & (unsigned)~st.mine))
            return;                      /* (a player has it) */
    } else {
        for (v = 0; v < NV; v++) {
            uint32_t s = (st.on >> v & 1u ? 0x40000000u : 0x80000000u) + (st.turn - st.since[v]);
            if ((!(st.on >> v & 1u) || (st.mine >> v & 1u)) && s > score)
                score = s, best = v;
        }
        if (best < 0)
            return;
        who = 1u << best;
    }
    note = self_note();
    vel = 0.35f + 0.65f * chance();
    len = st.set[W_LENGTH] > 0.98f ? 0.0f : mean * 0.15f * exp2f(4.75f * st.set[W_LENGTH]) * (0.6f + 0.8f * chance());
    for (v = 0; v < NV; v++)
        if (who >> v & 1u) {
            west_note(v, note);
            west_strike(v, vel);
            st.mine |= (uint8_t)(1u << v);
            st.left[v] = len;
        }
}
int west_going(void) { return self() && st.going; }

void west_init(void)
{
    static const voice_t zv;
    static const ping_t zp;
    static const float PLACE[NV] = {0.42f, 0.73f, 0.15f, 0.95f};
    int i, k;
    tables();
    unit_init();
    for (i = 0; i < NV; i++) {
        vo[i] = zv;
        vo[i].slope = 0.5f + 0.5f * rndf(&rng);
        vo[i].ou = 0.5f * rndf(&rng);
        vo[i].pc = rnd(&rng);
        vo[i].pm = rnd(&rng);
        vo[i].o[0].tab = vo[i].o[0].next = vo[i].o[1].tab = vo[i].o[1].next = tsine;
        vo[i].drive = 0.25f;
        vo[i].tap[4] = 1.0f;             /* LOW */
        st.note[i] = -1;
        for (k = 0; k < (int)N; k++)
            sent[i][k] = 0.0f;
        v_gate[i] = 0.0f;
    }
    for (i = 0; i < NP; i++)
        pg[i] = zp;
    ebb_ph = 0.5f + 0.5f * rndf(&rng);
    ebb_g = 1.0f;
    ping_wait = -1.0f;
    dcl = dcr = peak = 0.0f;
    hp.on = lp.on = 0;
    st.chord = 0;
    st.root = 38;                        /* D2 */
    st.on = 0;
    st.kept = 0x0F;
    for (i = 0; i < W_NSET; i++)
        west_lean(i, 0.0f);
    for (i = 0; i < NV; i++) {
        west_set(W_VOICE + 4 * i + V_LEVEL, 0.75f);
        west_set(W_VOICE + 4 * i + V_OCTAVE, 0.5f);
        west_set(W_VOICE + 4 * i + V_PAN, PLACE[i]);
    }
    west_set(W_EBB, 0.4f);
    west_set(W_PINGS, 0.0f);
    west_set(W_LOWCUT, 0.0f);
    west_set(W_HIGHCUT, 0.0f);
    west_patch(0);
    west_plain();
    for (i = 0; i < NV; i++)
        c_vel[i] = 1.0f;
    c_on = 0u;
    st.pedal = st.waits = st.nheld = st.mine = st.going = 0;
    st.step = 0;
    st.seed = rng ^ 0x5DEECE66u;
    st.seed = st.seed ? st.seed : 1u;
    c_bend = bend = 1.0f;
    stacked = 0.0f;
    notes();
    for (i = 0; i < W_NSET; i++)
        P[i] = c_set[i];
}

int west_fader(int layer, int k)
{
    int v = layer - WEST_PAGES;
    if (v < 0)
        return (layer < 3 ? 4 * layer : layer == 3 ? W_DEEP : layer == 4 ? W_ATTACK : W_SELF) + k;
    return v < NV ? W_VOICE + 4 * v + k : W_OWN + WEST_NOWN * (v - NV) + k;
}
float west_detent(int s, float x)
{
    const float D = 0.03f;
    if ((s < W_OWN || s >= W_DEEP) && s != W_GATE)
        return x;
    return x < 0.5f - D ? x * (0.5f / (0.5f - D)) : x > 0.5f + D ? 1.0f - (1.0f - x) * (0.5f / (0.5f - D)) : 0.5f;
}
float west_get(int s) { return s >= 0 && s < W_NSET ? st.set[s] : 0.0f; }
static void lean(int s)
{
    if (s >= 0 && s < W_NSET)
        c_set[s] = clampf(st.set[s] + st.lean[s], 0.0f, 1.0f);
}
void west_set(int s, float x)
{
    const int was = west_voices_now(), played = self();
    if (s >= 0 && s < W_NSET)
        st.set[s] = clampf(x, 0.0f, 1.0f);
    lean(s);
    if ((s == W_VOICES && west_voices_now() != was) || s == W_KEYS)
        st.nheld = 0;                    /* (a key held through it still lets its note go: west_key_up) */
    if (s == W_VOICES || s == W_DETUNE)
        notes();
    if (s == W_SELF && self() != played) {
        int v;
        st.seed ^= st.ms << 7 | 1u;      /* (never the same evening twice) */
        st.seed = st.seed ? st.seed : 1u;
        for (v = 0; v < NV; v++) {
            if (!self() && st.set[W_KEYS] >= 0.5f && (st.mine >> v & 1u))
                west_track(v);           /* (a drone's notes stay) */
            st.left[v] = 0.0f;
        }
        st.mine = self() ? st.on : 0;
        st.going = self() != 0;
        st.due = 0.2f;
    }
}
void west_lean(int s, float by)
{
    if (s >= 0 && s < W_NSET)
        st.lean[s] = clampf(by, -1.0f, 1.0f);
    lean(s);
}
float west_leaning(int s) { return s >= 0 && s < W_NSET ? st.lean[s] : 0.0f; }
void west_track(int v)
{
    if (v < 0 || v >= NV)
        return;
    if (!(st.on >> v & 1u)) {
        west_strike(v, 1.0f);
        return;
    }
    st.since[v] = ++st.turn;             /* (the one silent longest is the next a key takes) */
    c_on = st.on &= (uint8_t)~(1u << v);
    st.mine &= (uint8_t)~(1u << v);
    if (!st.on)
        st.nheld = 0;
}
void west_strike(int v, float vel)
{
    if (v < 0 || v >= NV)
        return;
    c_vel[v] = clampf(vel, 0.0f, 1.0f);
    c_hit[v] = c_hit[v] + 1u;
    st.waits &= (uint8_t)~(1u << v);
    st.mine &= (uint8_t)~(1u << v);
    c_on = st.on |= (uint8_t)(1u << v);
}
int west_voice_on(int v) { return (st.on >> v) & 1; }
void west_go(int on)
{
    int v;
    if (!on) {
        if (self())
            st.kept = st.going || st.on ? st.on & (uint8_t)~st.mine : st.kept;   /* (its own notes are not remembered) */
        else if (st.on)
            st.kept = st.on;
        c_on = st.on = st.nheld = st.mine = st.going = 0;
        return;
    }
    st.going = self() != 0;
    st.due = 0.0f;
    if (!st.kept && !self())
        st.kept = 0x0F;
    for (v = 0; v < NV; v++)
        if (st.kept >> v & 1u)
            west_strike(v, 1.0f);
}
void west_play(void) { west_go(!st.on && !west_going()); }
void west_chord(int c)
{
    if (c >= 0 && c < WEST_NCHORD) {
        int v;
        st.chord = c;
        for (v = 0; v < NV; v++)
            st.note[v] = -1;
        notes();
    }
}
int west_chord_now(void) { return st.chord; }
void west_root(int d)
{
    int r = st.root + d;
    if (r >= WEST_ROOT_LO && r <= WEST_ROOT_HI) {
        st.root = r;
        notes();
    }
}
int west_root_now(void) { return st.root; }
static void kinds(void)                   /* of waveform and filter: the unit's or a voice's own */
{
    int i;
    for (i = 0; i < NV; i++) {
        c_wave[i] = st.own_wave[i] < 0 ? st.wave : st.own_wave[i];
        c_filter[i] = st.own_filter[i] < 0 ? st.filter : st.own_filter[i];
    }
}
void west_wave(int w)
{
    if (w >= 0 && w < WEST_NWAVE)
        st.wave = w;
    kinds();
}
void west_filter(int k)
{
    if (k >= 0 && k < WEST_NFILTER)
        st.filter = k;
    kinds();
}
int west_filter_now(void) { return st.filter; }
void west_voice_filter(int v, int k)
{
    if (v >= 0 && v < NV && k >= -1 && k < WEST_NFILTER)
        st.own_filter[v] = k;
    kinds();
}
int west_voice_filter_now(int v) { return v >= 0 && v < NV ? st.own_filter[v] : -1; }
void west_voice_wave(int v, int w)
{
    if (v >= 0 && v < NV && w >= -1 && w < WEST_NWAVE)
        st.own_wave[v] = w;
    kinds();
}
int west_voice_wave_now(int v) { return v >= 0 && v < NV ? st.own_wave[v] : -1; }
int west_wave_now(void) { return st.wave; }
void west_plain(void)
{
    west_filter(0);
    west_set(W_ATTACK, DRONE_IN);
    west_set(W_DECAY, DRONE_IN);
    west_set(W_SUSTAIN, 1.0f);
    west_set(W_RELEASE, DRONE_OUT);
    west_set(W_VELOCITY, 0.5f);
    west_set(W_KEYS, 0.0f);
    west_set(W_GLIDE, 0.0f);
    west_set(W_VOICES, 0.0f);
    west_set(W_DETUNE, 0.35f);
    west_set(W_SELF, 0.0f);
    west_set(W_RANGE, 0.33f);
    west_set(W_LENGTH, 0.7f);
    west_set(W_SCALE, 0.0f);
}
void west_patch(int i)
{
    int k;
    i = i < 0 ? WEST_NPATCH - 1 : i >= WEST_NPATCH ? 0 : i;
    st.patch = i;
    for (k = 0; k < NV; k++)
        st.own_wave[k] = st.own_filter[k] = -1;
    for (k = W_OWN; k < W_OWN + WEST_NOWN * NV; k++)
        west_set(k, 0.5f);
    for (k = W_DEEP; k <= W_GATE; k++)
        west_set(k, k == W_GATE ? 0.5f : 0.0f);
    west_wave(PATCH[i].wave);
    for (k = 0; k < 8; k++)
        west_set(W_FOLD + k, u7(PATCH[i].set[k]));
    for (k = 0; k < NV; k++)
        west_set(W_VOICE + 4 * k + V_RATIO, u7(PATCH[i].ratio));
}
int west_patch_now(void) { return st.patch; }
const char *west_patch_name(int i) { return i >= 0 && i < WEST_NPATCH ? PATCH[i].name : "?"; }

/* a sound: which layout, how many settings, each of them in 32768ths (low byte first), then the small numbers */
#define SOUND 5
#define NO_FILTERS 1                     /* the first kind had none, the third brought page 5, the fourth GLIDE and on, the fifth SELF */
static const uint8_t SOUND_NSET[SOUND + 1] = {0, 83, 83, 89, 92, W_NSET};
_Static_assert(W_NSET == 96 && W_ATTACK == 83 && W_GLIDE == 89 && W_SELF == 92 && WEST_SOUND == 2 + 2 * W_NSET + 17, "a new layout: a new SOUND");
uint32_t west_keep(uint8_t *b)
{
    int i;
    *b++ = SOUND;
    *b++ = W_NSET;
    for (i = 0; i < W_NSET; i++) {
        uint32_t x = (uint32_t)(st.set[i] * 32768.0f + 0.5f);
        *b++ = (uint8_t)x;
        *b++ = (uint8_t)(x >> 8);
    }
    *b++ = (uint8_t)st.chord;
    *b++ = (uint8_t)st.root;
    *b++ = (uint8_t)st.wave;
    *b++ = self() && west_going() ? st.on & (uint8_t)~st.mine : st.on ? st.on : st.kept;
    for (i = 0; i < NV; i++)
        *b++ = (uint8_t)(st.own_wave[i] + 1);
    for (i = 0; i < NV; i++)
        *b++ = (uint8_t)(st.note[i] + 1);
    *b++ = (uint8_t)st.filter;
    for (i = 0; i < NV; i++)
        *b++ = (uint8_t)(st.own_filter[i] + 1);
    return WEST_SOUND;
}
int west_bring(const uint8_t *b, uint32_t n)
{
    const uint8_t *t;
    const int sounding = st.on || west_going();
    const uint8_t was = st.mine;
    int i, ns, filters;
    if (n < 2 || b[0] < 1 || b[0] > SOUND)
        return 0;
    ns = SOUND_NSET[b[0]];
    filters = b[0] > NO_FILTERS;
    t = b + 2 + 2 * ns;
    if (n != (uint32_t)(2 + 2 * ns + 12 + (filters ? 1 + NV : 0)) || b[1] != ns || t[0] >= WEST_NCHORD || t[1] < WEST_ROOT_LO || t[1] > WEST_ROOT_HI ||
        t[2] >= WEST_NWAVE || (filters && t[12] >= WEST_NFILTER))
        return 0;
    west_plain();
    for (i = 0; i < ns; i++)
        west_set(i, (float)(b[2 + 2 * i] | b[3 + 2 * i] << 8) * (1.0f / 32768.0f));
    st.chord = t[0];
    st.root = t[1];
    st.wave = t[2];
    st.filter = filters ? t[12] : 0;
    st.kept = t[3] & 0x0F ? t[3] & 0x0F : self() ? 0 : 0x0F;
    st.going = self() && sounding;
    for (i = 0; i < NV; i++) {
        st.own_wave[i] = t[4 + i] <= WEST_NWAVE ? t[4 + i] - 1 : -1;
        st.note[i] = t[8 + i] > WEST_NOTE_LO && t[8 + i] <= WEST_NOTE_HI + 1 ? t[8 + i] - 1 : -1;
        st.own_filter[i] = filters && t[13 + i] <= WEST_NFILTER ? t[13 + i] - 1 : -1;
    }
    for (i = 0; i < NV; i++)             /* (SELF's notes don't hang on in a synth) */
        if (!self() && st.set[W_KEYS] >= 0.5f && (was >> i & 1u) && (st.on >> i & 1u))
            west_track(i);
    st.mine = self() ? st.on & (uint8_t)~st.kept : 0;
    kinds();
    notes();
    return 1;
}

float west_voice_level(int v) { return v >= 0 && v < NV ? v_gate[v] : 0.0f; }
float west_ping_level(void) { return v_ping; }
float west_peak(void) { return v_peak; }
