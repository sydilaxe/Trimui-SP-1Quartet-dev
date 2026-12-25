/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The whole app but its window, against one to four SP-1s running the firmware's code. With a folder as its second
 * argument it also leaves pictures of the pages there. */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "scenes.h"
#include "ui.h"

enum { FOLD, FM, CUTOFF, RESONANCE };     /* the engine's settings 0..3 (west.h) */
typedef struct {
    void *so;
    void (*on)(uint32_t, void (*)(const uint8_t *, int, void *), void *);
    void (*rx)(const uint8_t *, int);
    void (*run)(uint32_t);
    void (*audio)(float *, float *, int);
    void (*fader)(int, float);
    float (*get)(int), (*lean)(int);
    int (*note)(int), (*voice)(int), (*shown)(void), (*kept)(void), (*filter)(int);
    float (*level)(int);
} Sp1;
#define NS 5
static Sp1 s[NS];
static const uint32_t ID[NS] = {0xA1B2C3D4u, 0x00000042u, 0xFFFFFFFFu, 0x80000001u, 0x12345678u};
/* the ports: which unit is in each; -1 a keyboard */
static int plug[MAXPORT], nplug, fails, lost;
static const char *dir, *shots;
static uint32_t t = 1000;

static void check(int ok, const char *w) { printf("%s %s\n", w, ok ? "ok" : "FAIL"); fails += !ok; }
static int count(void) { return nplug; }
static int name(int k, char *o, int n)
{
    if (k >= nplug) return 0;
    if (plug[k] < 0) snprintf(o, (size_t)n, "nanoKEYStudio");
    else snprintf(o, (size_t)n, plug[k] ? "Quartet_%d" : "Quartet", plug[k]);
    return 1;
}
typedef struct { uint8_t b[4]; int n, u; } Out;
static Out q[60000];
static int nq;
static int send_(int k, const uint8_t *b, int n)
{
    if (k < 0 || k >= nplug) { lost++; return 0; }
    if (plug[k] >= 0) s[plug[k]].rx(b, n);
    return 1;
}
static void from(const uint8_t *b, int n, void *ud)
{
    if (nq == 60000) { lost++; return; }
    memcpy(q[nq].b, b, (size_t)n);
    q[nq].n = n;
    q[nq++].u = (int)((Sp1 *)ud - s);
}
static void deliver(void)
{
    int i, k;
    for (i = 0; i < nq; i++)
        for (k = 0; k < nplug; k++)
            if (plug[k] == q[i].u) units_rx(k, q[i].b, q[i].n);
    nq = 0;
}
static void run(int ms)
{
    int i, k;
    static float l[256], r[256];
    for (i = 0; i < ms; i += 10) {
        t += 10;
        for (k = 0; k < NS; k++) {
            if (i % 40 == 0) s[k].audio(l, r, 256);
            s[k].run(t);
        }
        deliver();
        app_tick(t);
    }
}
static void press(int k) { app_key(k, 1, t); run(20); app_key(k, 0, t); run(20); }
static void presses(int k, int n) { while (n--) press(k); }
static void key(int st, int a, int b) { uint8_t m[3] = {(uint8_t)st, (uint8_t)a, (uint8_t)b}; int k; for (k = 0; k < nplug; k++) if (plug[k] < 0) units_rx(k, m, 3); run(20); }
static int had(const char *nm, char (*of)[NAMELEN], int n) { while (n--) if (!strcmp(of[n], nm)) return 1; return 0; }
static void start(void) { UnitsIo io = {count, name, send_, play_midi}; units_init(&io); app_init(dir); }
static void hold_keys(int v) { int u; for (u = 0; u < 4; u++) units_set(u, 0, CC_KEYS, v ? 127 : 0); run(100); }
static void shot(const char *nm)
{
    static uint32_t px[UI_W * UI_H];
    char p[500]; FILE *f; int i;
    memset(px, 0, sizeof px);
    ui_all();
    ui_draw(px, UI_W, NULL);
    for (i = 0; i < UI_W * UI_H; i++) if (px[i] >> 24 != 255) { check(0, "every pixel opaque"); break; }
    if (!shots) return;
    snprintf(p, sizeof p, "%s/%s.ppm", shots, nm);
    if (!(f = fopen(p, "wb"))) return;
    fprintf(f, "P6 %d %d 255\n", UI_W, UI_H);
    for (i = 0; i < UI_W * UI_H; i++) { fputc(px[i] >> 16 & 255, f); fputc(px[i] >> 8 & 255, f); fputc(px[i] & 255, f); }
    fclose(f);
}
static void item(int param, int col) { while (main_item[app.item][0] != param || main_item[app.item][1] != col) press(K_DOWN_); }
static void deep_at(int p, int col) { while (deep_row[app.row] != p) press(K_DOWN_); while (app.col < col) press(K_RIGHT_); while (app.col > col) press(K_LEFT_); }
static void sound_row(int r) { while (app.srow != r) press(K_DOWN_); }
static int on_count(void) { int n = 0, i, v; for (i = 0; i < nplug; i++) if (plug[i] >= 0) for (v = 0; v < 4; v++) n += s[plug[i]].voice(v); return n; }
static float level(int k) { return s[k].get(CUTOFF) * 127.0f; }

int main(int c, char **a)
{
    char p[600];
    int i, k, ok, n;
    dir = c > 1 ? a[1] : "build/test-data";
    shots = c > 2 ? a[2] : NULL;
    snprintf(p, sizeof p, "rm -rf '%s'", dir);
    if (system(p)) return 1;
    for (i = 0; i < NS; i++) {
        snprintf(p, sizeof p, "./build/sp1_%d.so", i);
        if (!(s[i].so = dlopen(p, RTLD_NOW | RTLD_LOCAL))) { printf("%s\n", dlerror()); return 1; }
#define GET(f) *(void **)&s[i].f = dlsym(s[i].so, "sp1_" #f)
        GET(on); GET(rx); GET(run); GET(audio); GET(fader); GET(get); GET(lean); GET(note); GET(voice); GET(shown); GET(kept); GET(filter); GET(level);
        s[i].on(ID[i], from, &s[i]);
    }

    /* ---- none, one, four, five */
    start(); check(nsound == 16, "it comes with sixteen sounds"); while (nsound) sounds_delete(0);
    ui_loading(1); shot("0-loading"); ui_loading(0);
    run(200); shot("0-none"); check(units_count() == 0, "no SP-1: nothing, no harm");
    presses(K_A_, 2); press(K_X_); press(K_START_);
    plug[0] = 0; nplug = 1; run(1500);
    check(units_count() == 1 && unit[0].id == ID[0], "one SP-1: found");
    for (n = 0, i = 0; i < NPARAM; i++) for (k = 0; k < 5; k++) { int b, cc; if (param_at(i, k, &b, &cc)) n += units_get(0, b, cc) < 0; }
    check(n == 0, "every setting of it known");
    shot("1-one");
    plug[1] = 1; plug[2] = -1; plug[3] = 2; plug[4] = 3; nplug = 5; run(2500);
    check(units_count() == 4 && unit[0].id == ID[0] && unit[1].id == ID[1] && unit[2].id == ID[2] && unit[3].id == ID[3], "three more and a keyboard: each its own place");
    plug[5] = 4; nplug = 6; run(1500);
    check(units_count() == 4 && units_spare() == 1, "a fifth: left alone");
    nplug = 5; run(1500);

    /* ---- which one is which */
    n = s[1].shown(); press(K_RIGHT_); press(K_RIGHT_);
    check(app.sel == 2 && s[1].shown() == n + 1 && s[2].shown() == 0, "choosing SP-1 2 flashes its lights, no other's");
    app_key(K_F1_, 1, t); press(K_RIGHT_); app_key(K_F1_, 0, t);
    check(app.sel == 3 && unit[2].id == ID[1] && unit[1].id == ID[2], "F1 and right: it changes places");
    run(2500);
    /* the hub pulled and everything back in other ports, the app started again */
    nplug = 0; run(300); check(units_count() == 0 && app.sel == 0, "all pulled out");
    plug[0] = 3; plug[1] = 1; plug[2] = 0; plug[3] = 2; plug[4] = -1; nplug = 5; run(2500);
    check(unit[0].id == ID[0] && unit[1].id == ID[2] && unit[2].id == ID[1] && unit[3].id == ID[3] && units_count() == 4, "other ports: the same places");
    app_save(); start(); run(2500);
    check(unit[0].id == ID[0] && unit[1].id == ID[2] && unit[2].id == ID[1] && unit[3].id == ID[3] && units_count() == 4, "the app started again: the same places");
    units_swap(1, 2); run(100);
    check(unit[1].id == ID[1], "back in order");

    /* ---- the simple controls */
    item(PR_CUTOFF, 0);
    s[1].fader(CUTOFF, 0.5f); run(100);
    float was[4]; for (i = 0; i < 4; i++) was[i] = level(i);
    presses(K_B_, 3); run(100);
    for (ok = 1, i = 0; i < 4; i++) ok &= fabsf(level(i) - was[i] + 3) < 0.7f;
    check(ok, "ALL: each cutoff down three from where it was");
    press(K_RIGHT_); presses(K_B_, 2);
    check(fabsf(level(0) - was[0] + 5) < 0.7f && fabsf(level(1) - was[1] + 3) < 0.7f, "SP-1 1 alone");
    app_key(K_B_, 1, t); run(2000); app_key(K_B_, 0, t); check(level(0) < 30, "held: it runs");
    item(PR_SOUND, 0); press(K_X_); check(!strcmp(sounds_label(0), "FOLD") && fabsf(s[0].get(FOLD) - 0.45f) < 0.01f, "the next patch");
    presses(K_B_, 2); check(!strcmp(sounds_label(0), "GROWL"), "round past the empty slots");
    item(PR_ON, 2); press(K_X_); check(s[0].voice(1) && !s[0].voice(0), "voice 2 on"); press(K_B_); check(!s[0].voice(1), "and off");
    press(K_LEFT_); press(K_START_); run(300); check(app.sel == 0 && on_count() == 16, "START: every voice of every SP-1");
    run(1500); s[2].fader(FOLD, 0.62f); run(60); check(unit[2].touched == 0 ? 0 : app.now - unit[2].touched < 200, "a hand on SP-1 3's fader: seen");

    /* ---- the sticks */
    app_stick(0, 0, 1); run(4000);
    for (ok = 1, i = 0; i < 4; i++) ok &= fabsf(s[i].lean(CUTOFF) - 0.25f) < 0.01f;
    check(ok, "left stick up: every cutoff leans a quarter");
    was[2] = s[2].get(CUTOFF); s[2].fader(CUTOFF, 0.3f); run(200);
    check(fabsf(s[2].get(CUTOFF) - 0.3f) < 0.01f && fabsf(s[2].lean(CUTOFF) - 0.25f) < 0.01f, "the fader goes on setting it underneath");
    app_stick(1, 0.6f, -0.5f); run(3000); shot("2-four");
    app_key(K_F1_, 1, t); run(4000); check(fabsf(s[0].lean(CUTOFF) - 1.0f) < 0.02f, "F1 held: all the way"); app_key(K_F1_, 0, t); run(4000);
    press(K_Y_); app_stick(0, 0, 0); app_stick(1, 0, 0); run(4000); check(fabsf(s[0].lean(CUTOFF) - 0.25f) < 0.01f, "Y: it stays");
    app_stick(0, 0, 1); run(4000); check(fabsf(s[0].lean(CUTOFF) - 0.5f) < 0.02f, "and the stick goes on from there");
    app_stick(0, 0, 0); press(K_Y_); run(6000); check(s[0].lean(CUTOFF) == 0, "Y again: let go, back to the fader");
    press(K_SELECT_); app_stick(0, 0, 1); app_stick(1, 0, -1); run(4000);
    check(play.layout == L_HALVES && s[0].lean(CUTOFF) > 0.2f && s[1].lean(CUTOFF) > 0.2f && s[2].lean(CUTOFF) < -0.2f && s[3].lean(CUTOFF) < -0.2f, "TWO EACH");
    press(K_SELECT_); app_stick(0, -1, 1); app_stick(1, 1, 0); run(5000);
    check(play.layout == L_PLACE && s[0].lean(FM) > 0.24f && fabsf(s[3].lean(FM)) < 0.01f, "PLACE: the top left corner is SP-1 1");
    press(K_SELECT_); run(5000); check(s[0].lean(28 + 1) != 0 && s[3].lean(FM) == 0, "VOICE: every SP-1's voice 1");
    app_stick(0, 0, 0); app_stick(1, 0, 0); press(K_SELECT_); run(5000);
    /* a loop */
    press(K_F2_); for (i = 0; i < 100; i++) { app_stick(0, 0, sinf((float)i * 0.0628f)); run(20); } app_stick(0, 0, 0); press(K_F2_);
    { float lo = 0, hi = 0; for (i = 0; i < 300; i++) { run(20); float x = s[1].lean(CUTOFF); lo = x < lo ? x : lo; hi = x > hi ? x : hi; } check(play.motion == M_LOOP && hi > 0.08f && lo < -0.08f, "a movement, looping by itself"); }
    app_key(K_F2_, 1, t); run(900); app_key(K_F2_, 0, t); run(8000); check(s[1].lean(CUTOFF) == 0, "stopped: back to nothing");

    /* ---- the deep page */
    press(K_RIGHT_); press(K_A_); check(app.view == V_DEEP, "A: the deep page");
    deep_at(PR_MORPH, 0); app_key(K_X_, 1, t); run(1200); app_key(K_X_, 0, t);
    deep_at(PR_NOTE, 3); presses(K_X_, 5); check(s[0].note(2) == 52, "voice 3 a note of its own");
    deep_at(PR_DRIVE, 3); presses(K_X_, 10); press(K_DOWN_); press(K_UP_); shot("3-deep");
    { int b, cc; param_at(PR_DRIVE, 3, &b, &cc); check(units_get(0, b, cc) == 74 && b == 3, "voice 3's own drive"); }
    press(K_SELECT_); check(param_get(0, PR_DRIVE, 3) == 64, "SELECT: plain again"); presses(K_X_, 10);
    app_key(K_F1_, 1, t); press(K_RIGHT_); app_key(K_F1_, 0, t); check(app.sel == 2 && app.view == V_DEEP, "F1 and right: the next SP-1, still editing");
    app_key(K_F1_, 1, t); press(K_LEFT_); app_key(K_F1_, 0, t); press(K_A_); check(app.view == V_MAIN && app.sel == 1, "A: closed");

    /* ---- the library */
    press(K_MENU_); shot("4-menu"); press(K_A_); check(app.view == V_SOUNDS, "MENU, SOUNDS");
    float want_morph = s[0].get(79 - 3); (void)want_morph;
    float all[90]; for (i = 0; i < 83; i++) all[i] = s[0].get(i);
    sound_row(S_NEW); press(K_A_); check(nsound == 1 && sound[0].parts == 1 && app.srow == S_LIB, "SP-1 1's sound saved on the Brick");
    press(K_X_); check(app.view == V_NAME, "naming it");
    { const char *w = "AMBER 1"; for (i = 0; i < 12; i++) { char to = i < 7 ? w[i] : ' '; while (app.name[i] != to) press(K_X_); if (i == 6) shot("5-name"); if (i < 11) press(K_RIGHT_); } }
    press(K_A_); check(app.view == V_SOUNDS && !strcmp(sound[0].name, "AMBER 1"), "named");
    press(K_LEFT_); sound_row(S_NEW); press(K_A_); check(nsound == 2, "all four saved as a set");
    for (i = 0; i < nsound && sound[i].parts != 4; i++) {}
    check(i < nsound, "with four parts"); k = i;
    /* something else on all of them, then the set */
    for (i = 0; i < 4; i++) { units_set(i, 0, CC_PATCH, 7); units_set(i, 0, CC_CHORD, 2); units_set(i, 0, CC_ROOT, 45); } run(500);
    sound_row(S_LIB + k); press(K_A_); run(800);
    for (ok = 1, i = 0; i < 83; i++) ok &= fabsf(s[0].get(i) - all[i]) < 0.6f / 127.0f + 0.001f || i >= 12 + 0;
    for (i = 0; i < 83; i++) if (fabsf(s[0].get(i) - all[i]) > 0.012f) { ok = 0; printf("  setting %d: %f was %f\n", i, s[0].get(i), all[i]); }
    check(ok && s[0].note(2) == 52, "the set back: SP-1 1 as it was, its note too"); check(!strcmp(sounds_label(1), sound[k].name), "and called by its name");
    /* the filter's kind: the unit's on the front page, a voice's on the edit page, in a sound, in one from before */
    press(K_MENU_); while (app.view != V_MAIN) press(K_MENU_);
    { int f0, b0, was_sel = app.sel; while (app.sel != 1) press(K_RIGHT_);
      item(PR_FILTER, 0); presses(K_X_, 2); run(100); check(s[0].filter(-1) == 2 && s[1].filter(-1) == 0, "the filter's kind: SP-1 1's alone");
      presses(K_B_, 3); run(100); check(s[0].filter(-1) == 7, "round");
      press(K_A_); deep_at(PR_FILTER, 2); presses(K_X_, 5); run(100); check(s[0].filter(1) == 4 && s[0].filter(0) == -1, "a voice's own"); shot("3-deep");
      press(K_MENU_); n = nsound; f0 = sounds_store(-1, 1); f0 = sounds_rename(f0, "KINDS"); check(nsound == n + 1 && f0 >= 0, "saved");
      units_set(0, 0, CC_FILTER, 1); units_set(0, 2, CC_FILTER, 0); run(200); sounds_play(f0, 1); run(800); check(s[0].filter(-1) == 7 && s[0].filter(1) == 4, "a sound has it");
      snprintf(p, sizeof p, "%s/sounds", dir); { char q[1400]; snprintf(q, sizeof q, "sed -i '/^[0-9]* 84 /d' '%s'/KINDS.txt", p); check(system(q) == 0, "made old"); }
      sounds_play(f0, 1); run(800); check(s[0].filter(-1) == 0 && s[0].filter(1) == -1, "a sound from before there were kinds: LOW");
      b0 = unit[0].val[0][CC_FILTER]; unit[0].val[0][CC_FILTER] = -1; units_set(0, 0, CC_FILTER, 3); run(100); check(s[0].filter(-1) == 0, "an SP-1 with no kinds: left alone"); unit[0].val[0][CC_FILTER] = (int16_t)b0;
      sounds_delete(f0); while (app.sel != was_sel) press(K_RIGHT_); }
    press(K_MENU_); app.menu = MENU_SOUNDS; press(K_A_);
    /* one sound onto SP-1 3, then into its first slot, for use on its own */
    presses(K_RIGHT_, 3); check(app.sel == 3, "SP-1 3");
    for (i = 0; strcmp(sound[i].name, "AMBER 1"); i++) {}
    sound_row(S_LIB + i); press(K_A_); run(500); check(s[2].note(2) == 52 && fabsf(s[2].get(CUTOFF) - all[CUTOFF]) < 0.012f, "SP-1 1's sound on SP-1 3");
    sound_row(0); press(K_Y_); run(300); check(s[2].kept() == 1 && s[0].kept() == 0 && !strcmp(sounds_slot_label(2, 0), "AMBER 1"), "Y: in its slot 1");
    shot("6-sounds");
    press(K_Y_); check(app.sure && s[2].kept() == 1, "again: it asks first"); run(3500); press(K_Y_); check(app.sure != 0, "too late: asks again"); press(K_Y_); check(!app.sure, "in time: done");
    /* unplugged, switched off, on: alone */
    s[2].on(ID[2], from, &s[2]); check(s[2].note(2) == 52 && fabsf(s[2].get(CUTOFF) - all[CUTOFF]) < 0.012f, "SP-1 3 off and on: it starts with it, no Brick");
    run(2500);
    sound_row(S_RESET); press(K_A_); check(s[2].kept() == 1, "reset: asks first"); press(K_A_); run(300); check(s[2].kept() == 0 && s[2].note(2) == -1 && !strcmp(sounds_label(2), "SINE"), "reset: as it came");
    for (i = 0; strcmp(sound[i].name, "AMBER 1"); i++) {}
    sound_row(S_LIB + i); press(K_SELECT_); check(nsound == 2, "delete: asks"); press(K_SELECT_); check(nsound == 1, "deleted");
    press(K_MENU_); check(app.view == V_MAIN, "MENU: back");
    { FILE *f; snprintf(p, sizeof p, "%s/sounds/BAD.txt", dir); f = fopen(p, "w"); fprintf(f, "quartet sound 1\npart\n9 9 9999\n-1 -1 -1\nx\n0 22 500\n0 22 64\n"); fclose(f);
      snprintf(p, sizeof p, "%s/sounds/JUNK.txt", dir); f = fopen(p, "w"); for (i = 0; i < 5000; i++) fputc(rand() & 255, f); fclose(f); }

    /* ---- a keyboard: learning it, macros, notes */
    start(); run(2500); check(nsound == 2, "a damaged file doesn't matter"); check(sounds_play(0, 0) == 1, "what can be read of it is"); run(200);
    press(K_MENU_); app.menu = MENU_SETUP; press(K_A_); while (app.trow != T_BIND) press(K_DOWN_);
    press(K_A_); check(play.learn == 0, "learning");
    for (i = 0; i < 10; i++) { key(0xB0, 20 + i, 10); key(0xB0, 20 + i, 11); check(play.learn == i, "a nudge isn't a turn"); key(0xB0, 20 + i, 40); }
    shot("7-setup"); 
    for (i = 0; i < 8; i++) { key(0x99, 36 + i, 90); key(0x89, 36 + i, 0); }
    check(play.learn == -1 && play.bind[B_MACRO1].num == 20 && play.bind[B_CHORD].num == 43, "ten knobs and eight pads, one after another"); press(K_MENU_);
    key(0xB0, 20, 127); run(4000); check(s[0].lean(CUTOFF) > 0.35f && s[3].lean(FOLD) > 0.15f, "knob 1: BRIGHTEN, on every SP-1");
    key(0xB0, 20, 0); key(0xB0, 26, 0); run(4000); check(fabsf(s[1].lean(CUTOFF) + 0.5f) < 0.02f, "the cutoff knob"); key(0xB0, 26, 64);
    key(0xB0, 29, 127); run(4000); check(s[1].lean(CUTOFF) > 0.4f, "the X/Y pad"); key(0xB0, 29, 64); run(3000);
    press(K_MENU_); app.menu = MENU_MACROS; press(K_A_); check(app.view == V_MACROS, "the macros' page");
    press(K_DOWN_); presses(K_X_, 2); press(K_RIGHT_); presses(K_X_, 2); presses(K_RIGHT_, 2); presses(K_X_, 4); shot("8-macros");
    check(play.macro[0].to[0].unit == 2 && play.macro[0].to[0].amount == 60 && cc_leans(0, play.macro[0].to[0].cc), "a macro's target changed"); press(K_MENU_);
    /* notes, spread */
    if (on_count()) press(K_START_);
    run(200);
    for (i = 0; i < 4; i++) { key(0x90, 60 + 2 * i, 100); key(0x80, 60 + 2 * i, 0); }
    for (ok = 1, i = 0; i < 4; i++) for (n = 0, k = 0; k < 4; k++) n += s[i].voice(k), ok &= k < 3 || n == 1;
    check(ok && on_count() == 4, "four notes: one on each SP-1, and they stay");
    key(0x90, 62, 100); check(on_count() == 3, "the same key: let go");
    for (i = 0; i < 20; i++) { key(0x90, 40 + i, 100); } check(on_count() == 16, "more than sixteen: the oldest give way"); shot("9-playing");
    key(0xB0, 123, 0); run(100); check(on_count() == 0, "all notes off");
    hold_keys(1); key(0x90, 50, 90); check(on_count() == 1, "held"); key(0x90, 50, 0); check(on_count() == 0, "let go");
    play.keys = KEYS_STACK; key(0x90, 50, 90); check(on_count() == 4 && s[0].voice(0) + s[0].voice(1) + s[0].voice(2) + s[0].voice(3) == 1, "stacked: one on each"); key(0x80, 50, 0);
    play.keys = KEYS_ZONES; key(0x90, 48, 90); key(0x90, 72, 90); n = 0; for (k = 0; k < 4; k++) n += s[0].voice(k) * 1 + s[3].voice(k) * 10; check(n == 11, "zones: low on SP-1 1, high on SP-1 4"); key(0x80, 48, 0); key(0x80, 72, 0);
    play.keys = KEYS_ONE; play.chosen = 2; key(0x90, 55, 90); n = 0; for (k = 0; k < 4; k++) n += s[2].voice(k); check(n == 1 && on_count() == 1, "one: only the chosen"); key(0x80, 55, 0);
    /* two SP-1s changing places with a key held, and a sound's name */
    { int was_sel = app.sel, f; play.keys = KEYS_ONE; play.chosen = 0; f = sounds_store(0, 1); while (app.view != V_MAIN) press(K_MENU_); while (app.sel != 1) press(K_RIGHT_); key(0x90, 57, 90);
      app_key(K_F1_, 1, t); press(K_RIGHT_); check(app.sel == 2 && !strcmp(sounds_label(1), sound[f].name), "changing places: its sound's name goes with it"); key(0x80, 57, 0); check(on_count() == 0, "and a held key still lets go"); press(K_LEFT_); app_key(K_F1_, 0, t);
      while (app.sel != was_sel) press(K_RIGHT_); }
    key(0xB0, 64, 127); play_keys_off(); key(0x90, 57, 90); key(0x80, 57, 0); check(on_count() == 0, "KEYS OFF lets the pedal go too");
    /* the envelope and velocity, the pedal */
    { float hard, soft; int f, nn; play.chosen = 0;
      units_set(0, 0, CC_ATTACK, 0); units_set(0, 0, CC_SUSTAIN, 127); units_set(0, 0, CC_RELEASE, 40); units_set(0, 0, CC_VELOCITY, 127); units_set(0, 0, CC_SLOPES, 0); run(1500);
#define LOUD (fmaxf(fmaxf(s[0].level(0), s[0].level(1)), fmaxf(s[0].level(2), s[0].level(3))))
      key(0x90, 55, 127); run(2500); hard = LOUD; key(0x80, 55, 0); run(4000); key(0x90, 55, 50); run(2500); soft = LOUD; check(hard > 0.9f && soft < 0.35f && soft > 0.1f, "velocity: from the keyboard to the SP-1");
      key(0xB0, 64, 127); key(0x80, 55, 0); check(on_count() == 1, "the pedal holds it"); key(0xB0, 64, 0); check(on_count() == 0, "and lets go");
      hold_keys(0); key(0x90, 55, 90); key(0x90, 55, 90); check(on_count() == 0, "KEYS STAY: again lets go");
      units_set(0, 0, CC_SUSTAIN, 0); key(0x90, 55, 90); key(0x90, 55, 90); check(on_count() == 1, "with nothing sustained, again strikes"); hold_keys(1); key(0x80, 55, 0);
      f = sounds_store(-1, 1); units_set(0, 0, CC_SUSTAIN, 50); run(100); sounds_play(f, 1); run(800); check(units_get(0, 0, CC_SUSTAIN) == 0 && s[0].get(83) == 0, "a sound has its envelope");
      nn = 0; { char q[1400]; snprintf(q, sizeof q, "sed -i '/^0 7[0-9] /d' '%s/sounds/%s.txt'", dir, sound[f].name); nn = system(q); }
      hold_keys(0); sounds_play(f, 1); run(800); check(!nn && units_get(0, 0, CC_SUSTAIN) == 127 && units_get(0, 0, CC_ATTACK) == 96, "one from before the envelopes: a drone's swell"); sounds_delete(f);
      { int was_sel = app.sel; while (app.view != V_MAIN) press(K_MENU_); while (app.sel != 1) press(K_RIGHT_); press(K_A_); deep_at(PR_VELOCITY, 0); presses(K_X_, 5); deep_at(PR_DECAY, 0); shot("10-envelope"); press(K_A_); while (app.sel != was_sel) press(K_RIGHT_); } }
    /* an update */
    { while (app.view != V_MAIN) press(K_MENU_); run(3000); strcpy(app.version, "0.1.0"); strcpy(app.newer, "0.2.0"); app.news = NEW_THERE;
      app_key(K_Y_, 1, t); for (n = 0, i = 0; i < 200; i++) { run(20); n |= app_offer(); } check(!n && app.view == V_MAIN, "an update: not in the middle of something"); app_key(K_Y_, 0, t);
      for (i = 0; i < 200 && !app_offer(); i++) run(20);
      check(app.view == V_UPDATE && i > 60, "offered when it is quiet"); app_key(K_A_, 1, t); app_key(K_A_, 0, t); check(!app.ask, "an A meant for the page before: not taken"); run(1000); shot("16-update"); press(K_A_); check(app.ask == ASK_INSTALL, "A: get it"); app.ask = 0;
      app.news = NEW_COMING; app.news_at = 60; press(K_B_); check(app.view == V_UPDATE, "it is let finish"); shot("17-getting"); app.news = NEW_FAILED; strcpy(app.why, "update check: cannot reach api.github.com, name or service not known, and so on and so on"); shot("18-failed"); press(K_B_); check(app.view == V_MAIN, "B: later");
      app.news = NEW_CURRENT; press(K_MENU_); app.menu = MENU_UPDATE; press(K_A_); check(app.view == V_UPDATE && app.ask == ASK_CHECK, "from the menu: looks"); app.ask = app.news = app.menu = 0; press(K_MENU_); }
    /* MONO and UNISON, the wheels, the sounds it comes with */
    { int was_keys = play.keys, h; static float l[256], r[256]; static char mine[MAXSOUND][NAMELEN];
      play.keys = KEYS_SPREAD;
      for (k = 0; k < 4; k++) param_play(k, PLAY_LEAD);
      play_keys_off(); run(300);
      key(0x90, 60, 90); run(50); key(0x90, 64, 90); run(50);
      check(on_count() == 2, "four SP-1s in MONO: a key each");
      key(0x90, 65, 90); run(50); key(0x90, 67, 90); run(50); key(0x90, 69, 90); run(50);
      for (n = k = 0; k < 4; k++) n += s[k].note(0) == 69;
      check(on_count() == 4 && n == 1, "a fifth key: one slides to it");
      key(0x80, 69, 0); run(50); for (n = k = 0; k < 4; k++) n += s[k].note(0) == 60;
      check(on_count() == 4 && n == 1, "and back when it is let go");
      key(0xB0, 64, 127); key(0x80, 60, 0); key(0x80, 64, 0); run(50); check(on_count() == 4, "the pedal"); key(0xB0, 64, 0); run(50); check(on_count() == 2, "and up");
      play_let_go(); run(50); check(on_count() == 0, "let go of"); key(0x80, 65, 0); key(0x80, 67, 0);
      play.keys = KEYS_ONE; play.chosen = 0; param_play(0, PLAY_UNISON); run(200);
      key(0x90, 60, 90); run(50); check(on_count() == 4 && s[0].note(0) == 60 && s[0].note(3) == 60 && units_get(0, 4, CC_NOTE) == 60, "UNISON: all four on it, and the app knows");
      { char w[20]; param_text(0, PR_PLAY, 0, w, sizeof w); check(!strcmp(w, "UNISON"), "PLAY says so"); }
      key(0xE0, 127, 127); run(100); check(unit[0].bend == 8191 && unit[1].bend == 0, "the pitch wheel: the SP-1 played, no other"); key(0xE0, 0, 64); run(100); check(unit[0].bend == 0, "and back");
      { float mw = play.macro[0].value; key(0xB0, 1, 127); check(play.macro[0].value == 1.0f, "the mod wheel: macro 1"); play.macro[0].value = mw; }
      key(0x80, 60, 0); run(50); check(on_count() == 0, "let go");
      param_play(0, PLAY_DRONE); units_set(0, 0, CC_VOICES, 64); for (k = 0; k < 4; k++) units_set(0, 0, CC_ON + k, 0);
      run(200); key(0x90, 60, 90); key(0x80, 60, 0); run(50); key(0x90, 67, 90); key(0x80, 67, 0); run(50); check(on_count() == 1 && s[0].note(0) == 67, "MONO as a drone: a key moves it");
      key(0x90, 67, 90); key(0x80, 67, 0); run(50); check(on_count() == 0, "the same again: let go");
      n = nsound; for (h = 0; h < n; h++) strcpy(mine[h], sound[h].name);
      sounds_starters(); check(nsound == n + 16, "the sounds it comes with: back"); param_play(0, PLAY_DRONE); run(100);
      for (h = 0; h < nsound; h++) {      /* each played from a drone, a low key and a high one */
          float e[2] = {0, 0}, pk = 0, z = 0, last = 0; int o; char w[90];
          if (had(sound[h].name, mine, n)) continue;
          param_play(0, PLAY_DRONE); run(100); sounds_play(h, 1); run(400);
          for (o = 0; o < 2; o++) {
              key(0x90, o ? 62 : 38, 100); run(20);
              for (i = 0; i < 190; i++) { s[0].audio(l, r, 256); for (k = 0; k < 256; k++) { float a = fabsf(l[k]) + fabsf(r[k]); e[o] += a * a / 4; pk = fmaxf(pk, fmaxf(fabsf(l[k]), fabsf(r[k]))); if (o) z += last < 0 && l[k] >= 0; last = l[k]; } }
              key(0x80, o ? 62 : 38, 0); run(20); for (i = 0; i < 400; i++) s[0].audio(l, r, 256);
          }
          snprintf(w, sizeof w, "%-12s low %.1f dB, high %.1f dB, peak %.2f, %.0f a second", sound[h].name, 10 * log10f(e[0] / 190 / 256 + 1e-12f), 10 * log10f(e[1] / 190 / 256 + 1e-12f), pk, z);
          check(e[0] / 48640 > 1e-5f && e[1] / 48640 > 1e-5f && pk < 0.95f && on_count() == 0, w);
      }
      for (h = nsound - 1; h >= 0; h--) if (!had(sound[h].name, mine, n)) sounds_delete(h);
      check(nsound == n, "only those deleted");
      for (k = 0; k < 4; k++) param_play(k, PLAY_DRONE);
      run(200); play_keys_off(); play.keys = was_keys; }
    /* a held note, and things unplugged */
    { int np = nplug, was[8], kb = -1; memcpy(was, plug, sizeof was); play.keys = KEYS_SPREAD; for (k = 0; k < np; k++) if (plug[k] < 0) kb = k;
      for (k = 0; k < 4; k++) param_play(k, PLAY_ORGAN); play_keys_off(); run(300); key(0x90, 60, 90); key(0x90, 64, 90); check(on_count() == 2, "two held");
      for (k = kb; k + 1 < np; k++) plug[k] = plug[k + 1]; nplug--; run(4000); check(on_count() == 0, "the keyboard unplugged: they let go"); memcpy(plug, was, sizeof was); nplug = np; run(4000);
      key(0x90, 60, 90); check(on_count() == 1, "and back"); plug[nplug++] = -1; run(20); key(0x80, 60, 0); run(4000); check(on_count() == 0, "let go just as something is plugged in"); nplug = np; run(4000);
      key(0x90, 60, 90); play_let_go(); check(on_count() == 0, "quitting lets go"); key(0x80, 60, 0);
      for (k = 0; k < 4; k++) param_play(k, PLAY_DRONE); run(100); key(0x90, 60, 90); n = on_count(); play_let_go(); check(on_count() == n && n == 1, "a drone stays"); play_keys_off(); run(200); }
    /* a loop, layers over it on other settings */
    { int was[3] = {play.pair[0], play.pair[1], play.layout}, p2; float cl, ch, x; play.layout = L_ALL; play.pair[0] = 0; play.pair[1] = 1; app_key(K_F2_, 1, t); run(900); if (play.motion) press(K_F2_); if (play.motion == M_OVER) press(K_F2_); if (play.motion) { app_key(K_F2_, 1, t); run(900); } app_key(K_F2_, 0, t); check(play.motion == M_IDLE && !play.layers, "F2 held: stopped");
#define SPAN(ms) for (cl = 9, ch = -9, i = 0; i < (ms) / 20; i++) { run(20); x = s[0].lean(CUTOFF); cl = fminf(cl, x); ch = fmaxf(ch, x); }
      units_set(0, 0, CC_FOLD, 64); press(K_F2_); app_stick(0, 0, 1); run(1500); app_stick(0, 0, 0); run(1500); press(K_F2_); check(play.motion == M_LOOP && play.layers == 1, "a loop of CUTOFF");
      SPAN(4000) check(ch - cl > 0.1f, "it moves it"); { float was_c = ch - cl; p2 = play.pair[0]; press(K_F2_); check(play.motion == M_OVER, "F2 again: adding"); press(K_L3_); check(play.pair[0] != p2, "L3: other settings");
        app_stick(0, 1, 0); run(1500); app_stick(0, 0, 0); run(500); press(K_F2_); check(play.motion == M_LOOP && play.layers == 2, "two layers"); run(3000);
        play.pair[0] = 3; SPAN(4000) check(ch - cl > was_c * 0.8f, "the first as it was, whatever the sticks move now"); }
      { float m0 = 9, m1 = -9; int cc = pair[1].x; for (i = 0; i < 200; i++) { run(20); x = play_now(0, 0, cc); m0 = fminf(m0, x); m1 = fmaxf(m1, x); } check(m1 - m0 > 0.1f, "and the second, on its own setting"); }
      press(K_F2_); run(500); press(K_F2_); check(play.layers == 2, "nothing moved: no layer");
      for (i = 0; i < 10; i++) { press(K_F2_); app_stick(1, 1, 0); run(100); app_stick(1, 0, 0); press(K_F2_); } check(play.layers == NLAYER && play.motion != M_IDLE, "eight at most");
      if (play.motion == M_OVER) press(K_F2_);
      app_key(K_F1_, 1, t); press(K_F2_); check(play.layers == NLAYER - 1, "F1 and F2: the last off"); app_key(K_F1_, 0, t); app_key(K_F2_, 1, t); run(900); app_key(K_F2_, 0, t); check(!play.motion && !play.layers, "held: all gone");
      play.pair[0] = was[0]; play.pair[1] = was[1]; play.layout = was[2]; run(3000); }
    { int np = nplug; const char *N2[4] = {"12-none", "13-one", "14-two", "15-three"}; int v = app.view; app.view = V_MAIN; for (i = 0; i < 4; i++) { nplug = i; run(3500); shot(N2[i]); } nplug = np; app.view = v; run(3500); check(units_count() == 4, "one, two and three SP-1s: in the middle"); }
    /* drone and synth: a switch, the envelopes, some of each */
    { int was_sel = app.sel; while (app.view != V_MAIN) press(K_MENU_); while (app.sel) press(K_RIGHT_); play.keys = KEYS_SPREAD; for (k = 0; k < 4; k++) param_play(k, PLAY_DRONE); play_keys_off(); if (!on_count()) press(K_START_); run(200);
      check(on_count() > 0 && !app_synth(), "a drone, sounding");
      app_key(K_F1_, 1, t); press(K_START_); app_key(K_F1_, 0, t); run(200); check(app_synth() && on_count() == 0, "F1 and START: a synth, silent till it is played");
      key(0x90, 60, 90); key(0x90, 64, 90); key(0x90, 67, 90); check(on_count() == 3, "a chord held"); shot("11-synth"); key(0x80, 60, 0); key(0x80, 64, 0); key(0x80, 67, 0); check(on_count() == 0, "and let go");
      item(PR_PLAY, 0); for (i = 0; i < NPLAY; i++) { char w[20]; press(K_X_); param_text(0, PR_PLAY, 0, w, sizeof w); check(!strcmp(w, how[(PLAY_KEYS + 1 + i) % NPLAY].name), w); }
      for (k = 0; k < 4; k++) param_play(k, PLAY_PLUCK); run(200); key(0x90, 60, 127); { float top = 0, l; for (i = 0; i < 5; i++) { l = 0; for (k = 0; k < 4; k++) for (n = 0; n < 4; n++) l = fmaxf(l, s[k].level(n)); top = fmaxf(top, l); run(20); }
        run(16000); l = 0; for (k = 0; k < 4; k++) for (n = 0; n < 4; n++) l = fmaxf(l, s[k].level(n));  check(top > 0.5f && l < 0.05f, "PLUCK: there at once, gone in two seconds with the key held"); } key(0x80, 60, 0);
      param_play(3, PLAY_DRONE); for (k = 0; k < 4; k++) units_set(3, 0, CC_ON + k, 127); run(200); const int note3 = units_get(3, 1, CC_NOTE); for (i = 0; i < 14; i++) key(0x90, 50 + i, 90); for (n = 0, k = 0; k < 4; k++) n += s[3].voice(k); check(n == 4 && units_get(3, 1, CC_NOTE) == note3 && on_count() == 16, "one drones on while the others are played");
      for (i = 0; i < 14; i++) key(0x80, 50 + i, 0); check(on_count() == 4, "and is all that is left");
      units_set(0, 0, CC_DECAY, 60); run(100); k = sounds_store(-1, 1); check(param_get(0, PR_PLAY, 0) == PLAY_MINE, "an envelope of one's own"); param_play(0, PLAY_DRONE); run(100); for (i = 0; i < 4; i++) units_set(0, 0, CC_ON + i, 127); run(100);
      sounds_play(k, 1); run(800); check(units_get(0, 0, CC_KEYS) == 127 && units_get(0, 0, CC_DECAY) == 60 && !s[0].voice(0), "a synth's sound brings its envelope");
      n = sounds_store(-1, 4); sounds_play(n, 1); run(800); check(units_get(0, 0, CC_KEYS) == 127 && units_get(0, 0, CC_DECAY) == 60, "a drone's sound gives a synth its timbre alone");
      units_set(3, 0, CC_KEYS, 0); play_onoff(3); for (k = 0; k < 4; k++) param_play(k, PLAY_DRONE); run(300); while (app.sel != was_sel) press(K_RIGHT_); }
    /* ---- by itself, and scenes */
    { int was_sel = app.sel; float a0[4] = {0}, lo, hi, big, prev; int g, notes_;
      while (app.view != V_MAIN) press(K_MENU_);
      while (app.sel) press(K_RIGHT_);
      app_stick(0, 0, 0); app_stick(1, 0, 0); play.macro[0].value = 0; play.pair[0] = 0; play.pair[1] = 1; play.layout = L_ALL; morph.time = 0;
      for (k = 0; k < 4; k++) { param_play(k, PLAY_DRONE); units_set(k, 0, CC_PATCH, k); units_set(k, 0, CC_CHORD, 0); } run(300);
      if (on_count()) press(K_START_);
      run(300); check(on_count() == 0, "all quiet");
      press(K_MENU_); app.menu = MENU_SELF; press(K_A_); run(200); check(app_self() && units_get(2, 0, CC_GOING) == 127, "the menu: they play by themselves");
      for (n = notes_ = 0, k = 0; k < 4; k++) { int last = -1; for (i = 0; i < 300; i++) { run(100); if (units_get(k, 1, CC_NOTE) != last) { last = units_get(k, 1, CC_NOTE); notes_++; } } n += s[k].voice(0) + s[k].voice(1) + s[k].voice(2) + s[k].voice(3); }
      check(n > 0 && notes_ > 8, "notes, and the Brick knows them"); check(unit[2].touched == 0 || app.now - unit[2].touched > 5000, "no hand's, though"); shot("16-self");
      press(K_START_); run(20000); check(on_count() == 0 && units_get(0, 0, CC_GOING) == 0, "START: they stop"); press(K_START_); run(20000); check(on_count() > 0, "and go on");
      sounds_starters(); for (i = 0; i < nsound && strcmp(sound[i].name, "WARM PAD"); i++) {} sounds_play(i, 2); run(800); check(units_get(1, 0, CC_SELF) == 64 && units_get(1, 0, CC_KEYS) == 127, "another sound: it goes on by itself in that"); param_play(1, PLAY_DRONE);
      press(K_MENU_); app.menu = MENU_SELF; press(K_A_); run(200); check(!app_self() && !units_get(3, 0, CC_GOING), "the menu again: no more");
      /* two scenes */
      for (k = 0; k < 4; k++) for (n = 0; n < 4; n++) units_set(k, 0, CC_ON + n, n < 2 ? 127 : 0);
      for (k = 0; k < 4; k++) { units_set(k, 0, CC_CUTOFF, 30); units_set(k, 0, CC_WAVE, 0); units_set(k, 0, CC_RESONANCE, 10); units_set(k, 0, CC_CHORD, 1); units_set(k, 0, CC_CHORD, 0); units_set(k, 2, CC_NOTE, 57); units_set(k, 3, CC_FOLD, 64); }
      run(500); press(K_MENU_); app.menu = MENU_SCENES; press(K_A_); check(app.view == V_SCENES, "the scenes' page"); shot("17-scenes-none"); press(K_A_); check(morph.to < 0, "an empty one: nothing"); press(K_Y_); check(scene[0].mask == 15, "scene 1 kept");
      for (k = 0; k < 4; k++) { units_set(k, 0, CC_CUTOFF, 110); units_set(k, 0, CC_WAVE, 3); units_set(k, 0, CC_RESONANCE, 50); units_set(k, 0, CC_CHORD, 2); units_set(k, 2, CC_NOTE, 62); units_set(k, 3, CC_FOLD, 90); for (n = 0; n < 4; n++) units_set(k, 0, CC_ON + n, n > 0 ? 127 : 0); }
      units_set(3, 0, CC_SELF, 90); run(500); press(K_DOWN_); press(K_Y_); check(scene[1].mask == 15, "scene 2 kept");
      press(K_UP_); press(K_A_); run(800);
      for (ok = 1, k = 0; k < 4; k++) ok &= units_get(k, 0, CC_CUTOFF) == 30 && fabsf(level(k) - 30) < 0.6f && units_get(k, 0, CC_WAVE) == 0 && units_get(k, 0, CC_CHORD) == 0 && s[k].voice(0) && s[k].voice(1) && !s[k].voice(2) && !s[k].voice(3) && s[k].note(1) == 57 && units_get(k, 0, CC_SELF) == 0;
      check(ok && morph.at == 1, "scene 1 at once: all as it was");
      /* over thirty seconds, evenly, finer than MIDI's steps */
      morph.time = 3; press(K_DOWN_); press(K_A_); check(morph.to == 1, "off to scene 2"); prev = s[0].get(CUTOFF) + s[0].lean(CUTOFF); big = 0; lo = prev;
      for (i = 0; i < 750; i++) { run(20); float x = s[0].get(CUTOFF) + s[0].lean(CUTOFF); big = fmaxf(big, fabsf(x - prev)); prev = x; if (i == 650) { shot("18-morph"); a0[0] = x; a0[1] = (float)units_get(0, 0, CC_WAVE); a0[2] = (float)units_get(1, 0, CC_WAVE); } }
      hi = prev; printf("  (halfway %.3f, the biggest step %.5f)\n", hi, big);
      check(fabsf(hi - (30 + 80 * 0.5f) / 127) < 0.02f && big < 0.5f / 127 && lo < hi, "halfway, halfway, and no step of a whole one"); check(a0[1] == 3 && a0[2] == 0, "the waveforms turn one after another");
      /* a hand on the way */
      units_set(1, 0, CC_CUTOFF, 5); s[2].fader(CUTOFF, 0.1f); run(16000);
      check(morph.at == 1 && units_get(1, 0, CC_CUTOFF) == 5 && units_get(2, 0, CC_CUTOFF) == 13 && units_get(2, 0, CC_RESONANCE) == 50, "what a hand moved on the way stays there, the rest goes on");
      check(units_get(0, 0, CC_CUTOFF) == 110 && s[0].lean(CUTOFF) == 0 && s[0].note(1) == 62 && !s[0].voice(0) && s[0].voice(3) && units_get(3, 0, CC_GOING) == 127, "and there"); check(!strcmp(sounds_label(0), "SCENE 2"), "it is called that"); shot("19-there");
      /* back, by hand; a keyboard pulled out on the way */
      morph.time = NTIME - 1; press(K_UP_); press(K_A_); run(3000); check(morph.at == 0 && units_get(0, 0, CC_CUTOFF) == 110, "BY HAND: it waits for the stick");
      app_stick(1, 1, 0); run(1500); check(morph.at > 0.2f && morph.at < 0.6f && s[0].lean(FM) == 0, "the right stick moves it along, and nothing else"); app_stick(1, 0, 0); run(500); { float m = morph.at; run(1000); check(morph.at == m, "and it stays"); g = nplug; nplug = 0; run(500); nplug = g; run(2500); check(morph.at == m && morph.to == 0, "the hub out and in again: still on the way"); }
      app_stick(1, 1, 0); run(4500); app_stick(1, 0, 0); run(500); check(morph.at == 1 && units_get(0, 0, CC_CUTOFF) == 30 && units_get(3, 0, CC_SELF) == 0 && s[3].voice(0) && s[3].voice(1) && !s[3].voice(2) && !s[3].voice(3) && s[3].note(1) == 57, "there; the one by itself has its voices back");
      app_stick(1, -1, 0); run(6000); app_stick(1, 0, 0); run(500); check(morph.at == 0 && units_get(0, 0, CC_CUTOFF) == 110 && units_get(0, 0, CC_WAVE) == 3 && s[0].note(1) == 62, "and all the way back");
      app_stick(1, 1, 0); run(1000); press(K_MENU_); run(2000); check(s[0].lean(FM) == 0, "the page closed with the stick pushed: it does nothing yet"); app_stick(1, 0, 0); run(500); app_stick(1, 1, 0); run(3000); check(s[0].lean(FM) > 0.2f, "till it is let go"); app_stick(1, 0, 0); run(6000);
      /* another sound for one of them; all of it again from the files */
      sounds_play(0, 1); run(1000); { int f = units_get(0, 0, CC_CUTOFF); morph.time = 1; run(8000); check(units_get(0, 0, CC_CUTOFF) == f && units_get(3, 0, CC_CUTOFF) == 30, "one given another sound: it is left at that"); }
      { FILE *fz; char q2[600]; app_save(); snprintf(q2, sizeof q2, "%s/scenes/5.txt", dir); if ((fz = fopen(q2, "w"))) { fprintf(fz, "quartet scene 1\npart 9 X\n0 22 5\npart 1 A\n0 22 500\n9 9 9\n0 22 50\njunk\npart\n0 21 4\n"); fclose(fz); } start(); run(2500);
        check(scene[0].mask == 15 && scene[1].mask == 15 && morph.time == 1 && scene[4].mask == 2, "started again: the scenes are there, a damaged one as far as it goes"); morph.time = 0; check(scenes_go(4) == 1, "and even that can be gone to"); run(300); check(units_get(1, 0, CC_CUTOFF) == 50, "for what it has"); }
      app.scene = 4; app.view = V_SCENES; press(K_SELECT_); check(scene[4].mask, "SELECT asks"); press(K_SELECT_); check(!scene[4].mask, "and empties"); app.view = V_MAIN;
      for (i = nsound - 1; i >= 0; i--) if (!strcmp(sound[i].name, "SLOW TIDE")) break;
      for (k = 0; k < 4; k++) { units_set(k, 0, CC_SELF, 0); param_play(k, PLAY_DRONE); units_set(k, 0, CC_CHORD, 1); units_set(k, 0, CC_CHORD, 0); for (n = 0; n < 4; n++) units_set(k, 0, CC_ON + n, 127); }
      play_onoff(-1);
      run(300); while (app.sel != was_sel && was_sel) press(K_RIGHT_); }
    key(0x99, 37, 90); run(100); check(on_count() == 4 && s[1].voice(0), "a pad: SP-1 2 on");
    /* the app dies: leans stand up by themselves */
    play.macro[0].value = 1; run(2000); check(s[1].lean(4) != 0, "leaning");
    for (i = 0; i < 500; i++) { t += 10; for (k = 0; k < NS; k++) s[k].run(t); } nq = 0;
    check(s[1].lean(4) == 0 && s[1].voice(0), "the Brick gone: the SP-1s play on, from their faders");
    run(6000); check(s[1].lean(4) != 0, "and back: it takes up again");
    check(lost == 0, "nothing sent to nowhere");
    /* any buttons, in any order */
    srand(3); { int drew = 0, badz = 0;
    for (i = 0; i < 20000; i++) {
        k = rand() % NKEY;
        if (app.quit) app.quit = 0;
        app_key(k, rand() & 1, t);
        if (rand() % 9 == 0) app_stick(rand() & 1, (float)(rand() % 201 - 100) / 100, (float)(rand() % 201 - 100) / 100);
        if (rand() % 5 == 0) { t += 10; for (n = 0; n < NS; n++) s[n].run(t); deliver(); app_tick(t); }
        if (rand() % 160 == 0) {     /* only what changed, against all of it */
            static uint32_t a[UI_W * UI_H], b[UI_W * UI_H], was[UI_W * UI_H]; static UiRect r[UI_RECTS]; int q, x, y;
            if (!drew) ui_all();
            n = ui_draw(a, UI_W, r); drew++;
            for (q = 0; q < n; q++) for (y = r[q].y; y < r[q].y + r[q].h; y++) memcpy(was + y * UI_W + r[q].x, a + y * UI_W + r[q].x, (size_t)r[q].w * 4);
            if (memcmp(was, a, sizeof a)) badz++;
            if (rand() % 4 == 0) { ui_draw(b, UI_W, NULL); if (memcmp(a, b, sizeof a)) badz++; ui_draw(a, UI_W, NULL); memcpy(was, a, sizeof a); }
        }
        if (rand() % 700 == 0) { nplug = rand() % 6; }
        if (nsound > 300) break;
    }
    check(1, "twenty thousand presses of anything"); check(drew > 50 && !badz, "the screen, a zone at a time, is what it is drawn whole"); }
    printf("PASS: %d failed\n", fails);
    return fails != 0;
}
