/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See ui.h. */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "scenes.h"
#include "font.h"

/* the SP-1's colours: a silver face, a warmer strip down its right side, black slots, white lights, one red mark */
#define TABLE 0xE4E3DEu
#define FACE 0xBFC1BDu
#define FACE_LIT 0xCFD1CDu
#define STRIP 0x9C9A88u
#define EDGE 0x7E807Bu
#define INK 0x1A1B1Au
#define FAINT 0x5E605Cu
#define SLOT 0x111211u
#define CAP 0xD9DBD7u
#define WHITE 0xFFFFFFu
#define RED 0xD8232Au
#define DARK 0x2A2B2Au

/* ---- zones: only what changed is drawn again. The pages below do not draw: each shape they ask for is written down,
 * and marks the zones (squares of the screen) it touches. A zone whose shapes are not last time's is drawn, from the
 * list, and handed to the screen; under a shape that covers a zone whole, nothing counts. So no page has to know what
 * changed on it, and none can forget to say. */

#define ZONE 32
#define ZW (UI_W / ZONE)
#define ZH (UI_H / ZONE)
enum { S_BOX, S_ROUND, S_TRIANGLE, S_WORDS, S_SHADE };
typedef struct {
    int kind, x0, y0, x1, y1;                       /* what it may touch, the ends not included */
    int cx0, cy0, cx1, cy1;                         /* what it covers whole */
    float x, y, w, h, r, line;
    uint32_t c;
    const Font *f;
    int text;
} Shape;
#define NSHAPE 1200
#define NTEXT 12000
static Shape shape[NSHAPE];
static char text[NTEXT];
static int nshape, ntext;
static uint64_t mark[ZH][ZW], shown[ZH][ZW];
static uint32_t *buf, *last_buf;
static int stride, last_stride;
static int X0, Y0, X1, Y1;                          /* where drawing is let */

static uint64_t mix(uint64_t h, uint64_t v)
{
    h = (h ^ v) * 0x9E3779B97F4A7C15u;
    return h ^ (h >> 29);
}
static uint32_t bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}
static void note(Shape s, const char *words)
{
    uint64_t h;
    int i, j, n = words ? (int)strlen(words) + 1 : 0;
    s.x0 = s.x0 < 0 ? 0 : s.x0;
    s.y0 = s.y0 < 0 ? 0 : s.y0;
    s.x1 = s.x1 > UI_W ? UI_W : s.x1;
    s.y1 = s.y1 > UI_H ? UI_H : s.y1;
    if (s.x0 >= s.x1 || s.y0 >= s.y1 || nshape == NSHAPE || ntext + n > NTEXT)
        return;
    h = mix(mix((uint64_t)s.kind + 1, s.c), (uint64_t)(uintptr_t)s.f);
    h = mix(h, (uint64_t)bits(s.x) << 32 | bits(s.y));
    h = mix(h, (uint64_t)bits(s.w) << 32 | bits(s.h));
    h = mix(h, (uint64_t)bits(s.r) << 32 | bits(s.line));
    for (i = 0; i < n; i++)
        h = mix(h, (uint8_t)words[i]);
    if (n)
        memcpy(text + ntext, words, (size_t)n);
    s.text = ntext;
    ntext += n;
    shape[nshape++] = s;
    for (j = s.y0 / ZONE; j <= (s.y1 - 1) / ZONE; j++)
        for (i = s.x0 / ZONE; i <= (s.x1 - 1) / ZONE; i++) {
            int whole = s.cx0 <= i * ZONE && s.cy0 <= j * ZONE && s.cx1 >= (i + 1) * ZONE && s.cy1 >= (j + 1) * ZONE;
            mark[j][i] = mix(whole ? 0 : mark[j][i], h);
        }
}

/* ---- shapes, as they are drawn */

static void blend(int x, int y, uint32_t c, float a)
{
    uint32_t *p, d;
    int k;
    if (x < X0 || y < Y0 || x >= X1 || y >= Y1 || a <= 0.0f)
        return;
    p = buf + y * stride + x;
    k = a >= 1.0f ? 256 : (int)(a * 256.0f);
    d = *p;
    *p = 0xFF000000u | ((((d & 0xFF00FFu) * (uint32_t)(256 - k) + (c & 0xFF00FFu) * (uint32_t)k) >> 8) & 0xFF00FFu) |
         ((((d & 0x00FF00u) * (uint32_t)(256 - k) + (c & 0x00FF00u) * (uint32_t)k) >> 8) & 0x00FF00u);
}
static void draw_box(int x, int y, int x1, int y1, uint32_t c)
{
    int i, j;
    x = x < X0 ? X0 : x;
    y = y < Y0 ? Y0 : y;
    x1 = x1 > X1 ? X1 : x1;
    y1 = y1 > Y1 ? Y1 : y1;
    c |= 0xFF000000u;
    for (j = y; j < y1; j++) {
        uint32_t *p = buf + j * stride;
        for (i = x; i < x1; i++)
            p[i] = c;
    }
}
static void draw_round(const Shape *s)
{
    const float x = s->x, y = s->y, w = s->w, h = s->h, r = s->r, line = s->line;
    float cx = x + w * 0.5f, cy = y + h * 0.5f, hx = w * 0.5f - r, hy = h * 0.5f - r;
    int i, j, x0 = s->x0 > X0 ? s->x0 : X0, x1 = s->x1 < X1 ? s->x1 : X1, y1 = s->y1 < Y1 ? s->y1 : Y1;
    for (j = s->y0 > Y0 ? s->y0 : Y0; j < y1; j++) {
        /* most of a row is well inside: filled at once */
        float dy = fabsf((float)j + 0.5f - cy) - hy;
        int in0 = 0, in1 = 0;
        if (line <= 0.0f && dy < r - 1.5f) {
            in0 = (int)(dy <= 0.0f ? x + 2 : x + r + 1);
            in1 = (int)(dy <= 0.0f ? x + w - 2 : x + w - r - 1);
            if (in1 > in0)
                draw_box(in0, j, in1, j + 1, s->c);
        }
        for (i = x0; i < x1; i++) {
            float dx, d;
            if (i >= in0 && i < in1) {
                i = in1 - 1;
                continue;
            }
            dx = fabsf((float)i + 0.5f - cx) - hx;
            if (dx <= 0.0f || dy <= 0.0f)
                d = (dx > dy ? dx : dy) - r;
            else
                d = sqrtf(dx * dx + dy * dy) - r;
            if (line > 0.0f)
                d = fabsf(d + line * 0.5f) - line * 0.5f;
            if (d < 0.5f)
                blend(i, j, s->c, 0.5f - d);
        }
    }
}
static void draw_triangle(const Shape *s)
{
    int i, j, x = (int)s->x, y = (int)s->y, n = (int)s->w;
    for (j = 0; j < n; j++)
        for (i = -n; i <= n; i++)
            blend(x + i, y + j, s->c, (float)j * 0.58f + 0.5f - (float)(i < 0 ? -i : i));
}
static const Glyph *glyph(const Font *f, char c) { return &f->g[c < 32 || c > 126 ? 0 : c - 32]; }
static void draw_words(const Shape *q)
{
    const char *s = text + q->text;
    int i, j, x = (int)q->x, y = (int)q->y;
    for (; *s; x += glyph(q->f, *s++)->adv) {
        const Glyph *g = glyph(q->f, *s);
        const uint8_t *p = q->f->px + g->at;
        if (x >= X1 || x + g->w + 1 <= X0)
            continue;
        for (j = 0; j < q->f->h; j++)
            for (i = 0; i < g->w; i += 2, p++) {
                blend(x + i, y + j, q->c, (float)(*p >> 4) / 15.0f);
                blend(x + i + 1, y + j, q->c, (float)(*p & 15) / 15.0f);
            }
    }
}
static void draw_shade(void)
{
    int i, j;
    for (j = Y0; j < Y1; j++) {
        uint32_t *p = buf + j * stride;
        for (i = X0; i < X1; i++)
            p[i] = 0xFF000000u | (((p[i] & 0xFEFEFEu) >> 1) + 0x101010u);
    }
}
static void draw_zones(int x0, int y0, int x1, int y1)
{
    int k = nshape - 1;
    X0 = x0;
    Y0 = y0;
    X1 = x1;
    Y1 = y1;
    while (k > 0 && !(shape[k].cx0 <= x0 && shape[k].cy0 <= y0 && shape[k].cx1 >= x1 && shape[k].cy1 >= y1))
        k--;                                        /* from the last that covers it whole */
    for (; k < nshape; k++) {
        const Shape *s = &shape[k];
        if (s->x0 >= x1 || s->x1 <= x0 || s->y0 >= y1 || s->y1 <= y0)
            continue;
        switch (s->kind) {
        case S_BOX: draw_box(s->x0, s->y0, s->x1, s->y1, s->c); break;
        case S_ROUND: draw_round(s); break;
        case S_TRIANGLE: draw_triangle(s); break;
        case S_WORDS: draw_words(s); break;
        case S_SHADE: draw_shade(); break;
        }
    }
}

/* ---- shapes, as the pages ask for them */

static void box(int x, int y, int w, int h, uint32_t c)
{
    note((Shape){.kind = S_BOX, .x0 = x, .y0 = y, .x1 = x + w, .y1 = y + h, .cx0 = x, .cy0 = y, .cx1 = x + w, .cy1 = y + h, .c = c},
         NULL);
}
/* a box with round corners; line > 0: only its outline that thick */
static void rbox(float x, float y, float w, float h, float r, uint32_t c, float line)
{
    Shape s = {.kind = S_ROUND, .x0 = (int)x - 1, .y0 = (int)y - 1, .x1 = (int)(x + w) + 2, .y1 = (int)(y + h) + 2,
               .x = x, .y = y, .w = w, .h = h, .r = r, .line = line, .c = c};
    if (line <= 0.0f) {                             /* (between its corners, up and down) */
        s.cx0 = (int)x + 2;
        s.cx1 = (int)(x + w) - 2;
        s.cy0 = (int)(y + r) + 2;
        s.cy1 = (int)(y + h - r) - 2;
    }
    note(s, NULL);
}
static void disc(float x, float y, float r, uint32_t c, float line) { rbox(x - r, y - r, 2 * r, 2 * r, r, c, line); }
static void triangle(int x, int y, int s, uint32_t c)
{
    note((Shape){.kind = S_TRIANGLE, .x0 = x - s, .y0 = y, .x1 = x + s + 1, .y1 = y + s, .x = (float)x, .y = (float)y, .w = (float)s,
                 .c = c}, NULL);
}

/* ---- words */

static int width(const Font *f, const char *s)
{
    int w = 0;
    for (; *s; s++)
        w += glyph(f, *s)->adv;
    return w;
}
static void put(const Font *f, int x, int y, uint32_t c, const char *s)
{
    int at = x, end = x;
    const char *p;
    for (p = s; *p; at += glyph(f, *p++)->adv)
        end = at + glyph(f, *p)->w + 1 > end ? at + glyph(f, *p)->w + 1 : end;
    note((Shape){.kind = S_WORDS, .x0 = x, .y0 = y, .x1 = end, .y1 = y + f->h, .x = (float)x, .y = (float)y, .c = c, .f = f}, s);
}
static void put_mid(const Font *f, int x, int y, uint32_t c, const char *s) { put(f, x - width(f, s) / 2, y, c, s); }
static void put_right(const Font *f, int x, int y, uint32_t c, const char *s) { put(f, x - width(f, s), y, c, s); }
static void put_fit(const Font *a, const Font *b, int x, int y, int w, uint32_t c, const char *s)
{
    if (width(a, s) <= w)
        put(a, x, y, c, s);
    else
        put(b, x, y + (a->h - b->h) / 2, c, s);
}

/* ---- the front page: the SP-1s */

#define FW 236
#define FH 566
#define FY 14
#define SW 34                     /* the strip */

static float here_now(int u, int bank, int cc)       /* 0..1: the setting with what leans on it */
{
    float v = (float)units_get(u, bank, cc) / 127.0f + play_now(u, bank, cc);
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static void cursor(int x, int y, int w, int h) { rbox((float)x, (float)y, (float)w, (float)h, 7, RED, 3); }

/* where an SP-1's face goes: those connected, side by side in the middle (with none, the four places) */
static int face_x(int u)
{
    int n = units_count(), i, k = 0, gap;
    if (!n)
        return 22 + u * (FW + 12);
    for (i = 0; i < u; i++)
        k += units_here(i);
    gap = n == 4 ? 12 : 28;
    return (UI_W - n * FW - (n - 1) * gap) / 2 + k * (FW + gap);
}

static void unit_face(int u)
{
    static const char *const FADER[4] = {"FOLD", "FM", "CUT", "RES"};
    int x = face_x(u), y = FY, i, sel = !app.sel || app.sel == u + 1, item = app.view == V_MAIN && sel ? app.item : -1;
    const Unit *q = &unit[u];
    char t[40];
    int recent = q->touched && app.now - q->touched < 900;
    if (!units_here(u)) {
        rbox((float)x, (float)y, FW, FH, 10, 0xC9C8C2u, 2);
        snprintf(t, sizeof t, "%d", u + 1);
        put_mid(&F_BIG, x + FW / 2, y + 220, 0xB5B4AEu, t);
        put_mid(&F_SMALL, x + FW / 2, y + 270, 0x8B8A84u, q->id ? "NOT HERE" : "NO SP-1");
        return;
    }
    /* the body, its strip with the red mark and the two dots */
    rbox((float)x + 2, (float)y + 4, FW, FH, 10, 0xCBCAC4u, 0);
    rbox((float)x, (float)y, FW, FH, 10, EDGE, 0);
    rbox((float)x + 1, (float)y + 1, FW - 2, FH - 2, 9, STRIP, 0);
    rbox((float)x + 1, (float)y + 1, FW - SW, FH - 2, 9, sel ? FACE_LIT : FACE, 0);
    box(x + FW - SW - 10, y + 1, 10, FH - 2, sel ? FACE_LIT : FACE);
    box(x + FW - SW, y + 1, 1, FH - 2, EDGE);
    triangle(x + FW - SW / 2, y + 22, 14, RED);
    snprintf(t, sizeof t, "%d", u + 1);
    put_mid(&F_BIG, x + FW - SW / 2, y + 48, INK, t);
    disc((float)x + FW - SW * 0.5f, (float)y + FH - 60, 4, INK, 0);
    disc((float)x + FW - SW * 0.5f, (float)y + FH - 44, 4, INK, 0);
    /* its level, up the strip */
    for (i = 0; i < 12; i++)
        rbox((float)x + FW - SW * 0.5f - 6, (float)y + 440 - 26 * (float)i, 12, 16, 3,
             q->meter[4] > (i * 10 + 2) ? (i > 10 ? RED : WHITE) : 0x858372u, 0);

    /* what it plays */
    snprintf(t, sizeof t, "SP-1  %04X", (unsigned)(q->id & 0xFFFFu));
    put(&F_SMALL, x + 14, y + 10, FAINT, t);
    if (units_get(u, 0, CC_SELF) > 0)     /* it plays by itself */
        put_right(&F_SMALL, x + FW - SW - 14, y + 10, units_get(u, 0, CC_GOING) >= 64 ? RED : FAINT, "SELF");
    if (item == 0)
        cursor(x + 7, y + 30, FW - SW - 14, 44);
    put_fit(&F_BIG, &F_MID, x + 14, y + 32, FW - SW - 26, INK, sounds_label(u));
    for (i = 1; i < 7; i++) {
        int p = main_item[i][0], yy = y + 76 + (i - 1) * 21;
        if (item == i)
            cursor(x + 7, yy - 1, FW - SW - 14, 24);
        put(&F_SMALL, x + 14, yy, FAINT, param[p].name);
        param_text(u, p, 0, t, sizeof t);
        put_right(width(&F_MID, t) > 112 ? &F_SMALL : &F_MID, x + FW - SW - 14, yy - 1, INK, t);
    }

    /* the faders: the white cap where it is set, the line where the sticks have it now */
    for (i = 0; i < 4; i++) {
        int cx = x + 30 + i * 47, top = y + 212, h = 166, cc = CC_FOLD + i, v = units_get(u, 0, cc);
        float now = here_now(u, 0, cc);
        int hot = recent && !q->touched_bank && q->touched_cc == cc;
        if (item == 7 + i)
            cursor(cx - 22, top - 10, 44, h + 48);
        rbox((float)cx - 9, (float)top, 18, (float)h, 9, SLOT, 0);
        if (v >= 0) {
            float cy = (float)(top + h - 9) - (float)(h - 18) * (float)v / 127.0f, ny = (float)(top + h - 9) - (float)(h - 18) * now;
            if (fabsf(ny - cy) > 0.8f) {
                float a = ny < cy ? ny : cy, b = ny < cy ? cy : ny;
                rbox((float)cx - 3, a, 6, b - a, 3, RED, 0);
                rbox((float)cx - 13, ny - 2, 26, 4, 2, RED, 0);
            }
            disc((float)cx, cy, hot ? 12 : 9, hot ? WHITE : CAP, 0);
        }
        put_mid(&F_SMALL, cx, top + h + 6, INK, FADER[i]);
    }

    /* the voices: a light (how open it is) over a button (on, pressed in) */
    for (i = 0; i < 4; i++) {
        int cx = x + 30 + i * 47, by = y + 462, on = units_get(u, 0, CC_ON + i) >= 64, m = q->meter[i];
        if (item == 11 + i)
            cursor(cx - 22, by - 42, 44, 124);
        disc((float)cx, (float)by - 22, 6, 0x4A4B49u, 0);
        if (m > 1)
            disc((float)cx, (float)by - 22, 3.0f + 7.0f * (float)m / 127.0f, WHITE, 0);   /* (as wide as it is open) */
        rbox((float)cx - 15, (float)by, 30, 62, 4, EDGE, 0);
        rbox((float)cx - 14, (float)by + 1, 28, 60, 3, on ? DARK : FACE_LIT, 0);
        snprintf(t, sizeof t, "%d", i + 1);
        put_mid(&F_MID, cx, by + 18, on ? WHITE : FAINT, t);
    }
    if (app.sel == u + 1)
        rbox((float)x - 5, (float)y - 5, FW + 10, FH + 10, 14, RED, 4);
}

/* ---- the foot: the sticks, what they move, what is going on */

static void stick(int s, int cx, int cy)
{
    float r = 50, x = play.stick[s][0], y = play.stick[s][1], rr = play.full ? 1.0f : (float[]){0.12f, 0.25f, 0.5f}[play.range];
    disc((float)cx, (float)cy, r, SLOT, 0);
    disc((float)cx, (float)cy, r * (0.2f + 0.8f * rr), 0x3A3B39u, 0);
    disc((float)cx + x * (r - 14), (float)cy - y * (r - 14), 15, CAP, 0);
}

static void foot(void)
{
    static const char *const MOTION[4] = {"F2 MOTION", "RECORDING", "LOOPING", "ADDING"};
    int lay = play.layout, y = 600;
    const Pair *a = &pair[play.pair[0]], *b = &pair[play.pair[1]];
    const char *l = lay == L_PLACE ? "WHICH SP-1" : lay == L_VOICES ? "WHICH VOICE" : a->name;
    const char *r = lay == L_HALVES ? a->name : b->name;
    char t[80];
    int i, n = 0;
    stick(0, 78, y + 54);
    stick(1, UI_W - 78, y + 54);
    put(&F_MID, 140, y + 2, INK, l);
    put(&F_SMALL, 140, y + 26, FAINT, lay == L_HALVES ? "SP-1 1 AND 2" : lay >= L_PLACE ? "L" : "ACROSS / UP");
    put_right(&F_MID, UI_W - 140, y + 2, INK, r);
    put_right(&F_SMALL, UI_W - 140, y + 26, FAINT, lay == L_HALVES ? "SP-1 3 AND 4" : "ACROSS / UP");
    snprintf(t, sizeof t, "STICKS: %s", layout_name[lay]);
    put_mid(&F_MID, UI_W / 2, y + 2, INK, t);
    put_mid(&F_SMALL, UI_W / 2, y + 26, play.full ? RED : FAINT, play.full ? "FULL RANGE" : "SUBTLE  (F1 HELD: FULL RANGE)");
    /* the macros, as four small slots */
    for (i = 0; i < NMACRO; i++) {
        int x = 352 + i * 82;
        rbox((float)x, (float)y + 56, 74, 10, 5, SLOT, 0);
        disc((float)x + 5 + 64 * play.macro[i].value, (float)y + 61, 6, CAP, 0);
        put_mid(&F_SMALL, x + 37, y + 70, FAINT, (const char *[]){"M1", "M2", "M3", "M4"}[i]);
    }
    disc(152, (float)y + 70, 6, play.held ? RED : 0xB5B4AEu, 0);
    put(&F_SMALL, 166, y + 60, play.held ? INK : FAINT, play.held ? "Y HOLDING" : "Y HOLD");
    disc(UI_W - 152, (float)y + 70, 6, play.motion == M_REC || play.motion == M_OVER ? RED : play.motion == M_LOOP ? DARK : 0xB5B4AEu, 0);
    snprintf(t, sizeof t, play.layers > 1 ? "%s %d" : "%s", MOTION[play.motion], play.layers);
    put_right(&F_SMALL, UI_W - 166, y + 60, play.motion ? INK : FAINT, t);

    if (app.now < app.say_until) {
        n = width(&F_MID, app.say);
        rbox((float)(UI_W - n) / 2 - 16, 698, (float)n + 32, 30, 15, DARK, 0);
        put_mid(&F_MID, UI_W / 2, 701, WHITE, app.say);
    } else if (!units_count()) {
        put_mid(&F_MID, UI_W / 2, 701, INK, "PLUG IN AN SP-1 WITH THE QUARTET FIRMWARE");
    } else {
        if (app.sel)
            snprintf(t, sizeof t, "EDITING SP-1 %d", app.sel);
        else if (morph.to >= 0 && morph.at < 1.0f)
            snprintf(t, sizeof t, "TO SCENE %d   %d %%", morph.to + 1, (int)(morph.at * 100.0f));
        else
            snprintf(t, sizeof t, units_count() == 1 ? "ONE SP-1" : "EDITING ALL %d TOGETHER", units_count());
        if (units_spare())
            snprintf(t + strlen(t), sizeof t - strlen(t), "   (%d MORE LEFT ALONE)", units_spare());
        put_mid(&F_MID, UI_W / 2, 701, INK, t);
    }
}

static void help(const char *s)
{
    box(0, UI_H - 34, UI_W, 34, DARK);
    put_mid(&F_SMALL, UI_W / 2, UI_H - 28, 0xE8E8E4u, s);
}

/* ---- the panel over the front page */

static void panel(int x, int y, int w, int h, const char *title)
{
    note((Shape){.kind = S_SHADE, .x1 = UI_W, .y1 = UI_H}, NULL);     /* the page behind, in shade */
    rbox((float)x, (float)y, (float)w, (float)h, 12, STRIP, 0);
    rbox((float)x, (float)y, (float)w - 40, (float)h, 12, FACE_LIT, 0);
    box(x + w - 52, y, 12, h, FACE_LIT);
    box(x + w - 40, y, 1, h, EDGE);
    triangle(x + w - 20, y + 22, 14, RED);
    disc((float)(x + w - 20), (float)(y + h - 46), 4, INK, 0);
    disc((float)(x + w - 20), (float)(y + h - 30), 4, INK, 0);
    put(&F_BIG, x + 22, y + 12, INK, title);
}
static void who(int right, int y)
{
    char t[40];
    int u = app_one();
    if (u < 0)
        snprintf(t, sizeof t, "NO SP-1");
    else if (app.sel)
        snprintf(t, sizeof t, "SP-1 %d   %s", app.sel, sounds_label(u));
    else
        snprintf(t, sizeof t, "ALL SP-1S");
    put_right(&F_MID, right, y, INK, t);
}


static void deep(void)
{
    static const int CX[5] = {300, 456, 578, 700, 822};
    int r, c, y, u = app_one();
    char t[32];
    panel(20, 12, 984, 716, "EDIT");
    who(940, 24);
    put_mid(&F_SMALL, CX[0], 56, FAINT, "UNIT");
    for (c = 1; c < 5; c++) {
        snprintf(t, sizeof t, "VOICE %d", c);
        put_mid(&F_SMALL, CX[c], 56, FAINT, t);
    }
    for (r = 0; r < 17; r++) {
        int k = app.top + r, p = deep_row[k];
        y = 82 + r * 37;
        if (p == PR_PLAY || p == PR_SELF || p == PR_ON || p == PR_SLOPES || p == PR_SOUND)   /* (a group's first) */
            box(40, y - 3, 890, 1, EDGE);
        put(&F_MID, 42, y + 3, k == app.row ? RED : INK, param[p].name);
        for (c = 0; c < 5; c++) {
            int b, cc, v = -1, w = c ? 112 : 176, x = CX[c] - w / 2, on = k == app.row && c == app.col, mixed = 0;
            uint32_t ink;
            if (!param_at(p, c, &b, &cc)) {
                if (on)
                    rbox((float)x, (float)y, (float)w, 30, 6, RED, 2);
                continue;
            }
            if (u >= 0)
                v = param_get(u, p, c);
            if (!app.sel)
                for (int o = 0; o < NU; o++)
                    mixed |= units_here(o) && param_get(o, p, c) != v;
            rbox((float)x, (float)y, (float)w, 30, 6, on ? DARK : FACE, 0);
            ink = on ? WHITE : INK;
            if (v >= 0 && (param[p].kind == K_LEVEL || param[p].kind == K_TIMBRE || param[p].kind == K_PAN || param[p].kind == K_TIME || param[p].kind == K_SELF || param[p].kind == K_LENGTH)) {
                /* a slot along the bottom: from the left, or from the middle for a voice's distance */
                int mid = (c && param[p].kind == K_TIMBRE) || param[p].kind == K_PAN || p == PR_GATE;
                float f = (float)v / 127.0f, a = mid ? (f < 0.5f ? f : 0.5f) : 0.0f, z = mid ? (f > 0.5f ? f : 0.5f) : f;
                float n = b < BANKS && cc < 32 ? here_now(u, b, cc) : f, in = (float)w - 16;
                rbox((float)x + 8, (float)y + 24, in, 3, 1.5f, on ? 0x555653u : 0xA3A5A1u, 0);
                rbox((float)x + 8 + in * a, (float)y + 24, in * (z - a) + 1, 3, 1.5f, ink, 0);
                if (fabsf(n - f) > 0.004f)
                    disc((float)x + 8 + in * n, (float)y + 25.5f, 4, RED, 0);
            }
            param_value_text(p, c, v, t, sizeof t);
            if (p == PR_SOUND && u >= 0 && !mixed)
                snprintf(t, sizeof t, "%s", sounds_label(u));
            if (mixed)
                snprintf(t + strlen(t), sizeof t - strlen(t), " ..");
            if (c && (!strcmp(t, "=")) && !on)
                ink = 0x8B8D88u;
            put_mid(&F_SMALL, CX[c], y + 2, ink, t);
        }
    }
    help("LEFT RIGHT voice   UP DOWN setting   X B change   SELECT plain   F1+LEFT RIGHT other SP-1   A close");
}

static void menu(void)
{
    int i;
    panel(332, 80, 360, 530, "QUARTET");
    for (i = 0; i < NMENU; i++) {
        int y = 140 + i * 50;
        if (i == app.menu)
            rbox(346, (float)y, 294, 42, 8, DARK, 0);
        put(&F_MID, 366, y + 9, i == app.menu ? WHITE : INK, i == MENU_SYNTH && app_one() >= 0 ? app_synth() ? "PLAY AS A DRONE" : "PLAY AS A SYNTH"
            : i == MENU_SELF && app_self() ? "NO MORE BY ITSELF" : menu_name[i]);
    }
    help("UP DOWN choose   A open   MENU back");
}

static void update_page(void)
{
    char t[80], a[60];
    const char *w = app.why;
    int y = 330, k;
    panel(182, 210, 660, 300, "UPDATE");
    snprintf(t, sizeof t, "THIS IS QUARTET %.20s", app.version);
    put(&F_MID, 206, 274, FAINT, t);
    t[0] = 0;
    switch (app.news) {
    case NEW_NONE: case NEW_CHECKING: snprintf(t, sizeof t, "LOOKING FOR A NEWER ONE"); break;
    case NEW_CURRENT: snprintf(t, sizeof t, "IT IS THE NEWEST"); break;
    case NEW_THERE: snprintf(t, sizeof t, "QUARTET %.20s IS OUT", app.newer); break;
    case NEW_NO_CHECK: snprintf(t, sizeof t, "COULD NOT LOOK: IS WI-FI ON?"); break;
    case NEW_COMING: snprintf(t, sizeof t, "GETTING %.20s", app.newer); break;
    case NEW_IN: snprintf(t, sizeof t, "DONE: STARTING %.20s", app.newer); break;
    default: snprintf(t, sizeof t, "IT DID NOT WORK. NOTHING IS CHANGED"); break;
    }
    put(&F_MID, 206, y, INK, t);
    if (app.news == NEW_THERE) {
        put(&F_SMALL, 206, y + 40, INK, "Your sounds and settings stay.");
        put(&F_SMALL, 206, y + 66, INK, "The SP-1s play on while the app starts again.");
    } else if (app.news == NEW_COMING) {
        rbox(206, (float)y + 50, 560, 14, 7, SLOT, 0);
        rbox(206, (float)y + 50, 14 + 5.46f * (float)app.news_at, 14, 7, RED, 0);
    } else if (app.news == NEW_NO_CHECK || app.news == NEW_FAILED) {
        for (; *w && y < 420; w += k, y += 26) {      /* (why, over a few lines) */
            for (k = 0; w[k] && k < (int)sizeof a - 1; k++)
                a[k] = w[k];
            for (; w[k] && k > 20 && w[k] != ' '; k--) {}
            a[k] = 0;
            put(&F_SMALL, 206, y + 40, FAINT, a);
        }
    }
    help(app.news == NEW_THERE || app.news == NEW_FAILED ? "A get it   B later (it is in the MENU)"
         : app.news == NEW_COMING || app.news == NEW_IN  ? "A moment"
         : app.news == NEW_NO_CHECK || app.news == NEW_CURRENT ? "A look again   B back" : "B back");
}

static void sounds_page(void)
{
    int r, u = app_one();
    char t[60], n[16];
    panel(20, 12, 984, 716, "SOUNDS");
    who(940, 24);
    for (r = 0; r < 15 && app.stop + r < S_LIB + nsound; r++) {
        int k = app.stop + r, y = 74 + r * 42, on = k == app.srow;
        uint32_t ink = on ? WHITE : INK, dim = on ? 0xC9C8C2u : FAINT;
        if (on)
            rbox(36, (float)y, 890, 36, 7, DARK, 0);
        if (k < S_RESET) {
            int kept = u >= 0 && units_get(u, 0, CC_KEPT) >= 0 && (units_get(u, 0, CC_KEPT) >> k & 1);
            snprintf(t, sizeof t, "IN THE SP-1   SLOT %d", k + 1);
            put(&F_MID, 52, y + 6, ink, t);
            put(&F_MID, 420, y + 6, kept ? ink : dim,
                !kept ? "empty" : app.sel || units_count() == 1 ? (sounds_slot_label(u, k)[0] ? sounds_slot_label(u, k) : "a sound") : "kept");
            if (k == 0)
                put_right(&F_SMALL, 910, y + 8, dim, "what it starts with, on its own");
            disc(396, (float)y + 18, 6, kept ? (on ? WHITE : INK) : 0x9A9B97u, kept ? 0 : 1.5f);
        } else if (k == S_RESET) {
            put(&F_MID, 52, y + 6, ink, app.sel ? "RESET THIS SP-1" : "RESET EVERY SP-1");
            put_right(&F_SMALL, 910, y + 8, dim, "empties the four slots");
        } else if (k == S_NEW) {
            box(36, y - 4, 890, 1, EDGE);
            put(&F_MID, 52, y + 6, ink, !app.sel && units_count() > 1 ? "+ SAVE ALL OF THESE AS A SET" : "+ SAVE THIS SOUND");
            snprintf(n, sizeof n, "%d", nsound);
            put_right(&F_SMALL, 910, y + 8, dim, n);
        } else {
            const Sound *s = &sound[k - S_LIB];
            put(&F_MID, 52, y + 6, ink, s->name);
            if (s->parts > 1) {
                snprintf(t, sizeof t, "set of %d", s->parts);
                put_right(&F_SMALL, 910, y + 8, dim, t);
            }
        }
    }
    help(app.srow < S_RESET    ? "LEFT RIGHT which SP-1   A play the slot   Y keep the sound now in it   SELECT empty it   MENU back"
         : app.srow == S_RESET ? "LEFT RIGHT which SP-1   A reset (twice)   MENU back"
         : app.srow == S_NEW   ? "LEFT RIGHT which SP-1   A save to the Brick   MENU back"
                               : "LEFT RIGHT which SP-1   A play it   X name   Y save over it   SELECT delete   MENU back");
}

static void scenes_page(void)
{
    int i, u;
    char t[60];
    panel(60, 60, 904, 630, "SCENES");
    snprintf(t, sizeof t, "GLIDE   %s", time_name[morph.time]);
    put_right(&F_MID, 888, 74, INK, t);
    for (i = 0; i < NSCENE; i++) {
        const Scene *s = &scene[i];
        const int y = 122 + i * 54, on = i == app.scene, to = i == morph.to;
        const uint32_t ink = on ? WHITE : INK;
        if (on)
            rbox(76, (float)y, 812, 46, 8, DARK, 0);
        snprintf(t, sizeof t, "%d", i + 1);
        put_mid(&F_BIG, 112, y + 7, to ? RED : ink, t);
        if (!s->mask)
            put(&F_MID, 160, y + 12, on ? 0xC9C8C2u : FAINT, "empty");
        for (u = 0; u < NU; u++)
            if (s->mask >> u & 1)
                put(&F_SMALL, 160 + u * 180, y + 14, units_here(u) ? ink : 0x9A9B97u, s->name[u][0] ? s->name[u] : "-");
    }
    /* the way there */
    rbox(92, 584, 780, 16, 8, SLOT, 0);
    if (morph.to >= 0)
        disc(100 + 764 * morph.at, 592, 13, RED, 0);
    if (morph.to < 0)
        snprintf(t, sizeof t, "ALL THE SP-1S AS THEY ARE, KEPT AND GLIDED BETWEEN");
    else if (morph.at >= 1.0f)
        snprintf(t, sizeof t, "AT SCENE %d", morph.to + 1);
    else
        snprintf(t, sizeof t, "TO SCENE %d   %d %%", morph.to + 1, (int)(morph.at * 100.0f));
    put_mid(&F_MID, 474, 618, INK, t);
    if (morph.to >= 0)
        put_mid(&F_SMALL, 474, 646, FAINT, "RIGHT STICK: ALONG AND BACK");
    help("UP DOWN which   A go there   X B how long it takes   Y keep what plays now   SELECT empty it   MENU back");
}

static void name_page(void)
{
    int i;
    char c[2] = {0, 0};
    panel(152, 250, 720, 200, "NAME");
    for (i = 0; i < NAMELEN - 1; i++) {
        int x = 180 + i * 52, on = i == app.name_at;
        rbox((float)x, 326, 46, 60, 6, on ? DARK : FACE, 0);
        c[0] = app.name[i];
        put_mid(&F_BIG, x + 23, 334, on ? WHITE : INK, c);
    }
    help("LEFT RIGHT letter   UP DOWN or X B change it   A done   MENU leave it as it was");
}

static void macros_page(void)
{
    static const char *const H[4] = {"SETTING", "SP-1", "VOICE", "AMOUNT"};
    static const int X[4] = {190, 420, 590, 760}, W_[4] = {220, 130, 160, 150};
    const Macro *m = &play.macro[app.mac];
    char t[40];
    int i, c, on = app.mrow == 0;
    panel(60, 120, 904, 440, "MACROS");
    for (i = 0; i < NMACRO; i++) {
        int x = 86 + i * 200;
        rbox((float)x, 180, 190, 84, 8, i == app.mac ? (on ? DARK : WHITE) : FACE, 0);
        snprintf(t, sizeof t, "%d  %s", i + 1, play.macro[i].name);
        put(&F_MID, x + 14, 190, i == app.mac && on ? WHITE : INK, t);
        rbox((float)x + 14, 230, 162, 14, 7, SLOT, 0);
        disc((float)x + 21 + 148 * play.macro[i].value, 237, 9, i == app.mac ? RED : CAP, 0);
    }
    for (c = 0; c < 4; c++)
        put_mid(&F_SMALL, X[c], 286, FAINT, H[c]);
    for (i = 0; i < NTARGET; i++) {
        const Target *q = &m->to[i];
        int y = 314 + i * 52;
        for (c = 0; c < 4; c++) {
            int at = app.mrow == i + 1 && app.mcol == c;
            if (c == 0)
                snprintf(t, sizeof t, "%s", q->cc ? cc_name(q->cc) : "NOTHING");
            else if (c == 1)
                snprintf(t, sizeof t, q->unit ? "%d" : "ALL", q->unit);
            else if (c == 2)
                snprintf(t, sizeof t, q->voice ? "%d" : "THE UNIT", q->voice);
            else
                snprintf(t, sizeof t, "%+d %%", q->amount);
            if (c && !q->cc)
                t[0] = 0;
            rbox((float)X[c] - (float)W_[c] * 0.5f, (float)y, (float)W_[c], 40, 6, at ? DARK : FACE, 0);
            put_mid(&F_MID, X[c], y + 8, at ? WHITE : INK, t);
        }
    }
    help(on ? "LEFT RIGHT which macro   X B turn it   SELECT back to nothing   DOWN what it moves   MENU back"
            : "UP DOWN LEFT RIGHT choose   X B change   SELECT take it out   MENU back");
}

static void setup_page(void)
{
    static const char *const N[T_BIND] = {"STICKS", "STICK RANGE", "GLIDE", "KEYS GO TO", "PLAY AS"}, *const R[3] = {"FINE", "SUBTLE", "WIDE"},
                      *const G[3] = {"QUICK", "EASY", "SLOW"};
    int r;
    char t[60];
    panel(60, 12, 904, 716, "SETUP");
    for (r = 0; r < 15 && app.ttop + r < NSETUP; r++) {
        int k = app.ttop + r, y = 74 + r * 42, on = k == app.trow;
        uint32_t ink = on ? WHITE : INK;
        const char *v = t;
        if (on)
            rbox(76, (float)y, 812, 36, 7, DARK, 0);
        if (k == T_BIND)
            box(76, y - 4, 812, 1, EDGE);
        if (k < T_BIND) {
            put(&F_MID, 92, y + 6, ink, N[k]);
            v = k == T_LAYOUT ? layout_name[play.layout] : k == T_RANGE ? R[play.range] : k == T_GLIDE ? G[play.glide]
                : k == T_KEYS ? keys_name[play.keys] : t;
            if (k == T_PLAY && app_one() >= 0)
                param_text(app_one(), PR_PLAY, 0, t, sizeof t);
            else if (k == T_PLAY)
                t[0] = 0;
        } else {
            const Bind *b = &play.bind[k - T_BIND];
            snprintf(t, sizeof t, "%s%s", k - T_BIND < B_XY_X ? "KNOB: " : k - T_BIND < B_PAD1 ? "" : "PAD: ", bind_name[k - T_BIND]);
            put(&F_MID, 92, y + 6, ink, t);
            if (play.learn == k - T_BIND)
                v = k - T_BIND < B_PAD1 ? "TURN OR SLIDE IT NOW" : "PRESS IT NOW";
            else if (!b->st)
                v = "not learned";
            else
                snprintf(t, sizeof t, "%s %d  CH %d", (b->st & 0xF0) == 0x90 ? "NOTE" : "CC", b->num, (b->st & 15) + 1);
        }
        put_right(&F_MID, 872, y + 6, play.learn == k - T_BIND && k >= T_BIND ? 0xFF6A6Fu : ink, v);
    }
    help(app.trow < T_BIND ? "UP DOWN choose   X B change   MENU back"
         : play.learn >= 0 ? "Move the keyboard's control: it goes on to the next one by itself   A stop"
                           : "A learn from here down   SELECT forget   MENU back");
}

static int loading;
void ui_loading(int on) { loading = on; }

static void page(void)
{
    int u;
    box(0, 0, UI_W, UI_H, TABLE);
    if (loading) {
        const int w = width(&F_BIG, "QUARTET");
        box((UI_W - w) / 2 - 26, 340, 10, 44, RED);
        put_mid(&F_BIG, UI_W / 2, 342, INK, "QUARTET");
        put_mid(&F_MID, UI_W / 2, 430, FAINT, "LOADING...");
        return;
    }
    for (u = 0; u < NU; u++)
        if (units_here(u) || !units_count())
            unit_face(u);
    foot();
    if (app.view == V_MAIN)
        help("LEFT RIGHT SP-1   UP DOWN X B change   A edit   START on/off   F1+START drone/synth   F2 loop   L3 R3 sticks   MENU");
    switch (app.view) {
    case V_DEEP: deep(); break;
    case V_MENU: menu(); break;
    case V_SOUNDS: sounds_page(); break;
    case V_SCENES: scenes_page(); break;
    case V_NAME: name_page(); break;
    case V_UPDATE: update_page(); break;
    case V_MACROS: macros_page(); break;
    case V_SETUP: setup_page(); break;
    }
    if (app.view != V_MAIN && app.now < app.say_until) {      /* over the panel too */
        int n = width(&F_MID, app.say);
        rbox((float)(UI_W - n) / 2 - 18, 694, (float)n + 36, 34, 17, RED, 0);
        put_mid(&F_MID, UI_W / 2, 699, WHITE, app.say);
    }
}

void ui_all(void) { last_buf = NULL; }

int ui_draw(uint32_t *px, int st, UiRect *out)
{
    int i, j, n = 0, all = px != last_buf || st != last_stride;
    static uint8_t now[ZH][ZW];
    last_buf = buf = px;
    last_stride = stride = st;
    nshape = ntext = 0;
    memset(mark, 0, sizeof mark);
    page();
    for (j = 0; j < ZH; j++)
        for (i = 0; i < ZW; i++) {
            now[j][i] = all || mark[j][i] != shown[j][i];
            shown[j][i] = mark[j][i];
        }
    /* zones side by side go as one, and rows alike under each other */
    for (j = 0; j < ZH; j++)
        for (i = 0; i < ZW; i++) {
            int a = i, b = j + 1, k, same = 1;
            UiRect r;
            if (!now[j][i])
                continue;
            while (i < ZW && now[j][i])
                i++;
            for (; b < ZH && same; b += same) {
                for (k = a; k < i; k++)
                    same &= now[b][k];
                if (same)
                    memset(&now[b][a], 0, (size_t)(i - a));
            }
            r = (UiRect){a * ZONE, j * ZONE, (i - a) * ZONE, (b - j) * ZONE};
            draw_zones(r.x, r.y, r.x + r.w, r.y + r.h);
            if (out)
                out[n] = r;
            n++;
        }
    return n;
}
