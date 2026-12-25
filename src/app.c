/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See app.h. */
#include "app.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "padnav.h"
#include "scenes.h"

App app;
static PadNav nav;
static int held[NKEY];
static char conf[460];
static uint32_t ticked, dirty;

const uint8_t main_item[NMAIN][2] = {{PR_SOUND, 0}, {PR_PLAY, 0}, {PR_CHORD, 0}, {PR_ROOT, 0}, {PR_WAVE, 0}, {PR_FILTER, 0}, {PR_VOLUME, 0}, {PR_FOLD, 0},
                                     {PR_FM, 0}, {PR_CUTOFF, 0}, {PR_RESONANCE, 0}, {PR_ON, 1}, {PR_ON, 2}, {PR_ON, 3}, {PR_ON, 4}};
const uint8_t deep_row[NDEEP] = {PR_WAVE, PR_MORPH, PR_FOLD, PR_SYMMETRY, PR_FOLDMOVE, PR_FM, PR_FINE, PR_FEEDBACK, PR_CROSS,
                                 PR_FILTER, PR_CUTOFF, PR_RESONANCE, PR_DRIVE, PR_GATE,
                                 PR_PLAY, PR_ATTACK, PR_DECAY, PR_SUSTAIN, PR_RELEASE, PR_VELOCITY, PR_KEYS, PR_VOICES, PR_GLIDE, PR_DETUNE,
                                 PR_SELF, PR_RANGE, PR_LENGTH, PR_SCALE,
                                 PR_ON, PR_NOTE, PR_OCTAVE, PR_RATIO, PR_LEVEL, PR_PAN,
                                 PR_SLOPES, PR_PACE, PR_DRIFT, PR_EBB, PR_PINGS, PR_LOWCUT, PR_HIGHCUT,
                                 PR_SOUND, PR_CHORD, PR_ROOT, PR_VOLUME};
const char *const menu_name[NMENU] = {"SOUNDS", "SCENES", "MACROS", "SETUP", "DRONE / SYNTH", "PLAY BY ITSELF", "KEYS OFF", "UPDATE", "QUIT"};

static void say(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    vsnprintf(app.say, sizeof app.say, f, a);
    va_end(a);
    app.say_until = app.now + 3000;
}
static void changed(void) { dirty = app.now + 2000; }

/* the units a change is for */
static int picked(int u) { return units_here(u) && (!app.sel || app.sel == u + 1); }
int app_one(void)
{
    int u;
    for (u = 0; u < NU; u++)
        if (picked(u))
            return u;
    return -1;
}
#define EACH(u) for (int u = 0; u < NU; u++) if (picked(u))

int app_synth(void)
{
    int u = app_one();
    return u >= 0 && units_get(u, 0, CC_KEYS) >= 64;
}
/* from a drone to a synth's voices, and back */
static void drone_synth(void)
{
    const int to = app_synth() ? PLAY_DRONE : PLAY_KEYS;
    if (app_one() < 0) {
        say("NO SP-1");
        return;
    }
    EACH(u)
        param_play(u, to);
    if (units_get(app_one(), 0, CC_KEYS) < 0)
        say("THIS SP-1 NEEDS NEWER FIRMWARE FOR THAT");
    else
        say(to == PLAY_DRONE ? "DRONE: START BRINGS IT IN, KEYS STAY ON" : "SYNTH: PLAY THE KEYBOARD.  PLAY PICKS THE ENVELOPE");
}

int app_self(void)
{
    int u = app_one();
    return u >= 0 && units_get(u, 0, CC_SELF) > 0;
}
static void by_itself(void)
{
    const int to = app_self() ? 0 : 64;
    if (app_one() < 0) {
        say("NO SP-1");
        return;
    }
    EACH(u)
        units_set(u, 0, CC_SELF, to);
    if (units_get(app_one(), 0, CC_SELF) < 0)
        say("THIS SP-1 NEEDS NEWER FIRMWARE FOR THAT");
    else
        say(to ? "BY ITSELF.  SELF, RANGE, LENGTH, SCALE: IN EDIT" : "IT PLAYS NO MORE BY ITSELF");
}

static void motion(void)
{
    const int was = play.motion;
    if (held[K_F1_]) {
        if (play_motion_undo())
            say(play.layers ? "THE LAST LAYER OFF: %d LEFT" : "THE LOOP IS GONE", play.layers);
        return;
    }
    play_motion(1);
    if (play.motion == M_OVER)
        say("ADDING LAYER %d.  L3 R3 PICK WHAT THE STICKS MOVE", play.layers);
    else if (was == M_LOOP)
        say("%d LAYERS IS ALL THERE IS.  F1+F2 TAKES ONE OFF", NLAYER);
    else if (was == M_REC && play.motion == M_LOOP)
        say("LOOPING.  F2 ADDS A LAYER, HELD DOWN STOPS IT");
}

static void next_chord(void)
{
    for (int u = 0; u < NU; u++)
        param_step(u, PR_CHORD, 0, 1, 0);
}

/* the first press asks, the same one again within three seconds does it */
static int sure(int what, const char *ask)
{
    if (app.sure == what && app.now < app.sure_until) {
        app.sure = 0;
        app.say_until = 0;
        return 1;
    }
    app.sure = what;
    app.sure_until = app.now + 3000;
    say("%s", ask);
    return 0;
}

/* ---- files */

void app_save(void)
{
    char t[470];
    FILE *f;
    int u, ok;
    dirty = 0;
    snprintf(t, sizeof t, "%s.new", conf);
    if (!(f = fopen(t, "w")))
        return;
    fprintf(f, "quartet 1\nstarters 1\n");
    for (u = 0; u < NU; u++)
        if (unit[u].id)
            fprintf(f, "place %d %u\n", u, (unsigned)unit[u].id);
    fprintf(f, "scene_time %d\n", morph.time);
    play_save(f);
    sounds_slots_save(f);
    ok = !fflush(f) && !fsync(fileno(f));
    ok &= !fclose(f);
    if (!ok || rename(t, conf))
        unlink(t);
}

void app_init(const char *data)
{
    char d[420], line[160], key[16];
    FILE *f;
    int at, starters = 0;
    memset(&app, 0, sizeof app);
    memset(held, 0, sizeof held);
    ticked = dirty = 0;
    pn_init(&nav);
    play_init();
    play_chord = next_chord;
    mkdir(data, 0755);
    snprintf(d, sizeof d, "%s/sounds", data);
    mkdir(d, 0755);
    sounds_init(d);
    snprintf(d, sizeof d, "%s/scenes", data);
    mkdir(d, 0755);
    scenes_init(d);
    snprintf(conf, sizeof conf, "%s/quartet.txt", data);
    f = fopen(conf, "r");
    while (f && fgets(line, sizeof line, f)) {
        unsigned id;
        int u;
        if (sscanf(line, "%15s %n", key, &at) < 1)
            continue;
        if (!strcmp(key, "starters")) {
            starters = 1;
        } else if (!strcmp(key, "place")) {
            if (sscanf(line + at, "%d %u", &u, &id) == 2 && u >= 0 && u < NU)
                units_place(u, id);
        } else if (!strcmp(key, "scene_time")) {
            if (sscanf(line + at, "%d", &u) == 1 && u >= 0 && u < NTIME)
                morph.time = u;
        } else if (!strcmp(key, "slot")) {
            sounds_slots_load(line + at);
        } else {
            play_load(key, line + at);
        }
    }
    if (f)
        fclose(f);
    if (!starters) {              /* once: one deleted stays away */
        sounds_starters();
        app_save();
    }
}

/* ---- pages */

static int clip(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void follow(int at, int *top, int rows)
{
    if (at < *top)
        *top = at;
    if (at >= *top + rows)
        *top = at - rows + 1;
}

/* another SP-1 (0: all), past places with none; its lights say which it is */
static void choose(int d)
{
    int k = app.sel;
    if (!units_count())
        return;
    do
        k = (k + d + NU + 1) % (NU + 1);
    while (k && !units_here(k - 1));
    if (k == app.sel)
        return;
    app.sel = k;
    app.sure = 0;
    if (k) {
        units_show(k - 1);
        play.chosen = k - 1;
    }
}
static void reorder(int d)
{
    int a = app.sel - 1, b = a + d;
    if (a < 0 || b < 0 || b >= NU)
        return;
    units_swap(a, b);
    sounds_swap(a, b);
    scenes_swap(a, b);
    play_swap(a, b);
    app.sel = b + 1;
    play.chosen = b;
    changed();
}

static void open_view(int v)
{
    app.view = v;
    app.sure = 0;
    play.learn = -1;
    if (v == V_SOUNDS)
        app.srow = clip(app.srow, 0, S_LIB + nsound - 1);
}

int app_offer(void)
{
    static uint32_t last;
    int k, busy = app.view != V_MAIN || play.motion == M_REC || play.motion == M_OVER;
    for (k = 0; k < NKEY; k++)
        busy |= held[k];
    if (busy || !last)
        last = app.now ? app.now : 1;
    if (app.now - last < 1500)
        return 0;
    last = 0;
    open_view(V_UPDATE);
    app.sure_until = app.now + 700;       /* (an A meant for what was there before doesn't count) */
    return 1;
}

static void sounds_key(const PnAction *a, int key)
{
    int i = app.srow - S_LIB, u, n = S_LIB + nsound, any = 0;
    if (a->kind == PN_MOVE) {
        if (a->dx)
            choose(a->dx);
        app.srow = (app.srow + a->dy + n) % n;
        app.sure = 0;
        return;
    }
    if (app_one() < 0 && key != K_X_ && key != K_SELECT_) {
        say("NO SP-1");
        return;
    }
    if (app.srow < S_RESET) {     /* a slot in the SP-1 */
        EACH(v)
            any |= units_get(v, 0, CC_KEPT) >> app.srow & 1;
        if (key == K_A_) {
            EACH(v)
                if (units_get(v, 0, CC_KEPT) >> app.srow & 1)
                    units_set(v, 0, CC_PATCH, 8 + app.srow);
            say(any ? "PLAYING SLOT %d" : "SLOT %d IS EMPTY", app.srow + 1);
        } else if (key == K_Y_ && (!any || sure(100 + app.srow, "Y AGAIN: OVER WHAT IS IN THE SLOT"))) {
            EACH(v)
                if (sounds_busy(v)) {
                    say("STILL SENDING: AGAIN IN A MOMENT");
                    return;
                }
            EACH(v) {
                sounds_kept(v, app.srow);
                units_keep(v, app.srow);
            }
            changed();
            say(app.srow ? "KEPT IN SLOT %d" : "KEPT IN SLOT %d: IT STARTS WITH THIS", app.srow + 1);
        } else if (key == K_SELECT_ && any && sure(110 + app.srow, "SELECT AGAIN: EMPTY THE SLOT")) {
            EACH(v) {
                units_forget(v, app.srow);
                sounds_slot_forget(v, app.srow);
            }
            changed();
            say("SLOT %d EMPTIED", app.srow + 1);
        }
    } else if (app.srow == S_RESET) {
        if (key == K_A_ && sure(120, app.sel ? "A AGAIN: EMPTY ITS FOUR SLOTS, START ON SINE" : "A AGAIN: EMPTY EVERY SP-1'S SLOTS")) {
            EACH(v) {
                units_forget(v, -1);
                sounds_slot_forget(v, -1);
            }
            changed();
            say("RESET");
        }
    } else if (app.srow == S_NEW) {
        if (key == K_A_) {
            u = sounds_store(-1, app.sel);
            if (u < 0) {
                say("COULD NOT SAVE");
            } else {
                app.srow = S_LIB + u;
                say("SAVED AS %s", sound[u].name);
            }
        }
    } else if (i < nsound) {
        if (key == K_A_) {
            say(sounds_play(i, app.sel) ? "%s" : "COULD NOT READ %s", sound[i].name);
        } else if (key == K_Y_ && sure(200, "Y AGAIN: SAVE THIS SOUND OVER IT")) {
            say(sounds_store(i, app.sel) < 0 ? "COULD NOT SAVE" : "SAVED OVER %s", sound[i].name);
        } else if (key == K_X_) {
            memset(app.name, ' ', NAMELEN - 1);
            app.name[NAMELEN - 1] = 0;
            memcpy(app.name, sound[i].name, strlen(sound[i].name));
            app.name_i = i;
            app.name_at = 0;
            open_view(V_NAME);
        } else if (key == K_SELECT_ && sure(210, "SELECT AGAIN: DELETE IT")) {
            say("DELETED %s", sound[i].name);
            sounds_delete(i);
            app.srow = clip(app.srow, 0, S_LIB + nsound - 1);
        }
    }
}

static void scenes_key(const PnAction *a, int key, int d)
{
    const int i = app.scene, mask = scene[i].mask;
    int u, n = 0;
    if (a->kind == PN_MOVE) {
        app.scene = (i + a->dy + NSCENE) % NSCENE;
        app.sure = 0;
    } else if (d) {
        morph.time = clip(morph.time + d, 0, NTIME - 1);
        changed();
    } else if (key == K_A_) {
        for (u = 0; u < NU; u++)
            n += units_here(u) && (mask >> u & 1);
        if (!mask)
            say("SCENE %d IS EMPTY: Y KEEPS ONE THERE", i + 1);
        else if (!n)
            say("IT HAS NOTHING FOR THE SP-1S HERE");
        else if (!scenes_go(i))
            say("STILL LISTENING TO THE SP-1S: AGAIN IN A MOMENT");
        else
            say(morph.time == NTIME - 1 ? "RIGHT STICK: ALONG AND BACK" : morph.time ? "ON THE WAY TO SCENE %d" : "SCENE %d", i + 1);
    } else if (key == K_Y_ && !units_count()) {
        say("NO SP-1");
    } else if (key == K_Y_ && (!mask || sure(300 + i, "Y AGAIN: OVER WHAT IS IN IT"))) {
        say(scenes_store(i) ? "KEPT AS SCENE %d" : "NOT KEPT: AGAIN IN A MOMENT", i + 1);
    } else if (key == K_SELECT_ && mask && sure(310 + i, "SELECT AGAIN: EMPTY IT")) {
        say(scenes_delete(i) ? "SCENE %d EMPTIED" : "COULD NOT EMPTY IT", i + 1);
    }
}

static void name_step(int d)
{
    static const char C[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
    const char *p = strchr(C, app.name[app.name_at]);
    int i = p && *p ? (int)(p - C) : 0;
    app.name[app.name_at] = C[(i + d + 38) % 38];
}

/* a macro's setting: none, then everything a stick can lean on */
static void target_step(Target *t, int col, int d)
{
    int c;
    if (col == 0) {
        c = t->cc;
        do
            c = c + d < 0 ? 31 : (c + d) % 32;
        while (c && !cc_leans(0, c));
        t->cc = c;
        if (t->voice && !cc_leans(t->voice, c))
            t->voice = 0;
    } else if (col == 1) {
        t->unit = (t->unit + d + NU + 1) % (NU + 1);
    } else if (col == 2) {
        t->voice = cc_leans(1, t->cc) ? (t->voice + d + BANKS) % BANKS : 0;
    } else {
        t->amount = clip(t->amount + 5 * d, -100, 100);
    }
    changed();
}

static void setup_step(int d)
{
#define ROUND(x, n) (x) = ((x) + d + (n)) % (n)
    switch (app.trow) {
    case T_LAYOUT: ROUND(play.layout, NLAYOUT); break;
    case T_RANGE: ROUND(play.range, 3); break;
    case T_GLIDE: ROUND(play.glide, 3); break;
    case T_KEYS: ROUND(play.keys, NKEYS); break;
    case T_PLAY:
        EACH(u)
            param_step(u, PR_PLAY, 0, d, 0);
        return;
    default: return;
    }
#undef ROUND
    changed();
}

/* the D-pad, A, B, X, Y, SELECT, START: what they do is the page's */
static void act(const PnAction *a, int key)
{
    int d = a->kind == PN_CHANGE ? a->dir : 0, big = a->speed == PN_COARSE;
    switch (app.view) {
    case V_MAIN:
        if (a->kind == PN_MOVE) {
            if (a->dx && held[K_F1_])
                reorder(a->dx);
            else if (a->dx)
                choose(a->dx);
            app.item = (app.item + a->dy + NMAIN) % NMAIN;
        } else if (d) {
            EACH(u)
                param_step(u, main_item[app.item][0], main_item[app.item][1], d, big);
        } else if (key == K_A_) {
            open_view(V_DEEP);
        } else if (key == K_SELECT_) {
            play.layout = (play.layout + 1) % NLAYOUT;
            say("STICKS: %s", layout_name[play.layout]);
            changed();
        }
        break;
    case V_DEEP:
        if (a->kind == PN_MOVE) {
            if (a->dx && held[K_F1_])
                choose(a->dx);
            else
                app.col = clip(app.col + a->dx, 0, NVOICE);
            app.row = (app.row + a->dy + NDEEP) % NDEEP;
        } else if (d) {
            EACH(u)
                param_step(u, deep_row[app.row], app.col, d, big);
        } else if (key == K_SELECT_) {
            EACH(u)
                param_plain(u, deep_row[app.row], app.col);
        } else if (key == K_A_) {
            open_view(V_MAIN);
        }
        break;
    case V_MENU:
        if (a->kind == PN_MOVE) {
            app.menu = (app.menu + a->dy + NMENU) % NMENU;
        } else if (key == K_A_) {
            switch (app.menu) {
            case MENU_SOUNDS: open_view(V_SOUNDS); break;
            case MENU_SCENES: open_view(V_SCENES); break;
            case MENU_MACROS: open_view(V_MACROS); break;
            case MENU_SETUP: open_view(V_SETUP); break;
            case MENU_SYNTH: drone_synth(); open_view(V_MAIN); break;
            case MENU_SELF: by_itself(); open_view(V_MAIN); break;
            case MENU_KEYS_OFF: play_keys_off(); open_view(V_MAIN); break;
            case MENU_UPDATE:
                open_view(V_UPDATE);
                app.ask = app.news == NEW_THERE || app.news == NEW_COMING || app.news == NEW_IN ? app.ask : ASK_CHECK;
                break;
            default: app.quit = 1;
            }
        }
        break;
    case V_SOUNDS:
        sounds_key(a, key);
        break;
    case V_SCENES:
        scenes_key(a, key, d);
        break;
    case V_NAME:
        if (a->kind == PN_MOVE && a->dx) {
            app.name_at = clip(app.name_at + a->dx, 0, NAMELEN - 2);
        } else if (a->kind == PN_MOVE) {
            name_step(a->dy);
        } else if (d) {
            name_step(d);
        } else if (key == K_A_) {
            int i = sounds_rename(app.name_i, app.name);
            if (i < 0) {
                say("THAT NAME IS TAKEN, OR EMPTY");
            } else {
                app.srow = S_LIB + i;
                open_view(V_SOUNDS);
                changed();
            }
        }
        break;
    case V_UPDATE:
        if (key == K_A_ && app.now >= app.sure_until && (app.news == NEW_THERE || app.news == NEW_FAILED))
            app.ask = ASK_INSTALL;
        else if (key == K_A_ && (app.news == NEW_NO_CHECK || app.news == NEW_CURRENT))
            app.ask = ASK_CHECK;
        else if (key == K_B_ && app.news != NEW_COMING)
            open_view(V_MAIN);
        break;
    case V_MACROS:
        if (a->kind == PN_MOVE) {
            if (a->dx && app.mrow == 0)
                app.mac = (app.mac + a->dx + NMACRO) % NMACRO;
            else
                app.mcol = clip(app.mcol + a->dx, 0, 3);
            app.mrow = (app.mrow + a->dy + NTARGET + 1) % (NTARGET + 1);
        } else if (d && app.mrow == 0) {
            float *v = &play.macro[app.mac].value;
            *v = *v + (big ? 0.05f : 0.01f) * (float)d;
            *v = *v < 0.005f ? 0.0f : *v > 1.0f ? 1.0f : *v;
        } else if (d) {
            target_step(&play.macro[app.mac].to[app.mrow - 1], app.mcol, d);
        } else if (key == K_SELECT_) {
            if (app.mrow == 0)
                play.macro[app.mac].value = 0.0f;
            else
                play.macro[app.mac].to[app.mrow - 1].cc = 0;
            changed();
        }
        break;
    case V_SETUP:
        if (a->kind == PN_MOVE) {
            play.learn = -1;
            app.trow = (app.trow + a->dy + NSETUP) % NSETUP;
        } else if (d) {
            setup_step(d);
        } else if (key == K_A_ && app.trow >= T_BIND) {
            play.learn = play.learn >= 0 ? -1 : app.trow - T_BIND;
        } else if (key == K_SELECT_ && app.trow >= T_BIND) {
            play.bind[app.trow - T_BIND].st = 0;
            changed();
        }
        break;
    }
}

void app_key(int k, int down, uint32_t now)
{
    PnAction a;
    app.now = now;
    if (k < 0 || k >= NKEY)
        return;
    held[k] = down;
    if (k <= K_B_ || k == K_X_) {     /* these repeat, by padnav (A among them, but doesn't) */
        if (pn_button(&nav, k, down, now, &a))
            act(&a, k);
        return;
    }
    if (k == K_F1_) {
        play.full = down;
        return;
    }
    if (!down) {
        if (k == K_F2_)
            play_motion(0);
        return;
    }
    memset(&a, 0, sizeof a);
    a.kind = PN_BUTTON;
    switch (k) {
    case K_F2_: motion(); break;
    case K_L3_: play.pair[0] = (play.pair[0] + 1) % NPAIR; changed(); break;
    case K_R3_: play.pair[1] = (play.pair[1] + 1) % NPAIR; changed(); break;
    case K_START_:
        if (held[K_F1_])
            drone_synth();
        else
            play_onoff(app.sel ? app.sel - 1 : -1);
        break;
    case K_MENU_:
        pn_release_all(&nav);
        open_view(app.view == V_MAIN ? V_MENU : app.view == V_NAME ? V_SOUNDS : V_MAIN);
        break;
    case K_Y_:
        if (app.view == V_SOUNDS || app.view == V_SCENES)
            act(&a, k);
        else
            play_hold();
        break;
    default: act(&a, k);
    }
}

void app_stick(int s, float x, float y)
{
    play.stick[s & 1][0] = x;
    play.stick[s & 1][1] = y;
}

void app_tick(uint32_t now)
{
    PnAction a[8];
    static int here, learned = -1;
    int i, n;
    app.now = now;
    n = pn_tick(&nav, now, a, 8);
    for (i = 0; i < n; i++)
        act(&a[i], a[i].button);
    if (now - ticked < TICK_MS)
        return;
    ticked = now - ticked > 200 ? now : ticked + TICK_MS;
    units_tick(now);
    sounds_tick();
    play.taken = app.view == V_SCENES && morph.to >= 0;
    scenes_tick(play.taken ? play.stick[1][0] : 0.0f);
    play_tick();
    if (units_count() != here) {      /* one came or went */
        if (units_count() > here)
            changed();
        here = units_count();
        if (app.sel && !units_here(app.sel - 1))
            app.sel = 0;
    }
    if (play.learn >= 0 && app.view == V_SETUP)
        app.trow = T_BIND + play.learn;
    if (learned != play.learn) {
        learned = play.learn;
        changed();
    }
    follow(app.row, &app.top, 17);
    follow(app.srow, &app.stop, 15);
    follow(app.trow, &app.ttop, 15);
    if (dirty && now >= dirty)
        app_save();
}
