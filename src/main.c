/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Quartet for the TrimUI Brick Pro: the window, the buttons and sticks, and the MIDI ports. What it does with them is
 * app.c's. After the skeleton in trimui-brick-resources (the screen's opaqueness, its wake and its renderer made again
 * are lessons from there).
 *
 * Settings (env): QUARTET_WINDOWED=1, QUARTET_JOYMAP=A=1,..., QUARTET_DATA=<folder>, QUARTET_SCREEN_WAKE (mux_launch.sh). */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "app.h"
#include "brick_input.h"
#include "https.h"
#include "midi.h"
#include "ui.h"
#include "update.h"

/* ---- MIDI: brickio's thread reads, this one takes it */

typedef struct { unsigned gen; uint8_t dev, n, b[30]; } Chunk;
#define NCHUNK 4096
static Chunk ring[NCHUNK];
static unsigned rhead, rtail;
static int overrun;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Uint32 wake_type;

static void raw(int dev, const uint8_t *b, int n, uint64_t t, void *ud)
{
    unsigned gen = midi_ports_gen();
    int first;
    pthread_mutex_lock(&lock);
    first = rhead == rtail;
    while (n > 0) {
        Chunk *c = &ring[rhead % NCHUNK];
        int k = n > (int)sizeof c->b ? (int)sizeof c->b : n;
        if (rhead - rtail == NCHUNK) {
            overrun = 1;
            break;
        }
        c->gen = gen;
        c->dev = (uint8_t)dev;
        c->n = (uint8_t)k;
        memcpy(c->b, b, (size_t)k);
        rhead++;
        b += k;
        n -= k;
    }
    pthread_mutex_unlock(&lock);
    if (first && wake_type) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = wake_type;
        SDL_PushEvent(&e);
    }
}
static void take(void)
{
    for (;;) {
        Chunk c;
        pthread_mutex_lock(&lock);
        if (rhead == rtail) {
            pthread_mutex_unlock(&lock);
            return;
        }
        c = ring[rtail++ % NCHUNK];
        pthread_mutex_unlock(&lock);
        if (c.gen == midi_ports_gen())    /* (else the port numbers have moved since: everyone is asked again) */
            units_rx(c.dev, c.b, c.n);
    }
}

_Static_assert(NEW_THERE == UP_AVAILABLE && NEW_FAILED == UP_FAILED && NEW_CHECKING == UP_CHECKING && NEW_COMING == UP_INSTALLING, "app.h's are appupdate.h's");

/* ---- the screen */

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static uint32_t px[UI_W * UI_H];
static int remake, fails, whole = 1;          /* whole: the texture has nothing in it yet */
static Uint32 rebuilt;

static void make_screen(int renderer)
{
    if (tex)
        SDL_DestroyTexture(tex);
    tex = NULL;
    if (renderer) {
        if (ren)
            SDL_DestroyRenderer(ren);
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
        if (!ren)
            ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    }
    tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, UI_W, UI_H) : NULL;
    if (tex)
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
    rebuilt = SDL_GetTicks();
    whole = 1;
}
/* MustardOS on the Brick Pro: the screen may stay dark once the window opens (double fork: never waited for) */
static void screen_wake(void)
{
    const char *cmd = getenv("QUARTET_SCREEN_WAKE");
    pid_t p;
    if (!cmd || !*cmd)
        return;
    p = fork();
    if (p == 0) {
        if (fork() == 0) {
            execl("/bin/sh", "sh", cmd, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0)
        waitpid(p, NULL, 0);
}
/* draws what changed, and shows it: nothing, most of the time */
static void present(void)
{
    static UiRect r[UI_RECTS];
    static int frames;
    static Uint32 last;
    int bad, i, n = ui_draw(px, UI_W, r);
    if (remake)
        make_screen(remake == 2);
    remake = 0;
    if (!n && !whole && tex && ren && frames > 60 && SDL_GetTicks() - last < 1000)
        return;
    last = SDL_GetTicks();
    if (whole)
        r[0] = (UiRect){0, 0, UI_W, UI_H}, n = 1;
    bad = !tex;
    for (i = 0; i < n && !bad; i++) {
        const SDL_Rect to = {r[i].x, r[i].y, r[i].w, r[i].h};
        bad = SDL_UpdateTexture(tex, &to, px + r[i].y * UI_W + r[i].x, UI_W * 4) < 0;
    }
    whole = bad;
    if (ren) {
        SDL_RenderClear(ren);
        bad |= !tex || SDL_RenderCopy(ren, tex, NULL, NULL) < 0;
        SDL_RenderPresent(ren);
    } else {
        bad = 1;
    }
    if (bad && SDL_GetTicks() - rebuilt > 1000)
        make_screen(++fails > 2 || !ren);
    if (++frames == 10)
        screen_wake();
    if (frames == 60 && getenv("QUARTET_SCREEN_WAKE"))    /* after the wake's second pass */
        make_screen(1);
}

/* ---- a newer version, from GitHub: looked for a few times, a minute apart, once Wi-Fi may be up */

static void updates(Uint32 now)
{
    static int tries, set, offered;
    static Uint32 next = 6000, done;
    const char *e = getenv("QUARTET_UPDATE");
    const int off = e && *e == '0';
    const UpdateStatus *s = update_status();
    if (!off && tries < 5 && (Sint32)(now - next) >= 0 && (s->state == UP_IDLE || s->state == UP_CHECK_FAILED)) {
        tries++;
        next = now + 60000;
        app.ask = ASK_CHECK;
    }
    if (app.ask && !set++) {
        update_setup(&quartet_release);
        if (https_init("Quartet/" QUARTET_VERSION " (TrimUI Brick)", "cacert.pem"))
            fprintf(stderr, "update: no certificates, so no HTTPS\n");
    }
    if (app.ask == ASK_CHECK)
        update_check_start();
    else if (app.ask == ASK_INSTALL)
        update_install_start(".");
    app.ask = ASK_NOTHING;
    if (app.news != s->state) {
        app.news = s->state;
        snprintf(app.newer, sizeof app.newer, "%s", s->latest);
        snprintf(app.why, sizeof app.why, "%s", s->err);
        fprintf(stderr, "update: state %d, latest %s %s\n", app.news, app.newer, app.news == NEW_NO_CHECK || app.news == NEW_FAILED ? app.why : "");
        done = now;
    }
    app.news_at = s->progress;
    if (app.news == NEW_THERE && !offered)
        offered = app.view == V_UPDATE || app_offer();
    if (app.news == NEW_IN && now - done > 1200)
        app.quit = 1;
}

static volatile sig_atomic_t stop;
static void on_stop(int s) { stop = 1; }

int main(void)
{
    static const signed char KEY[BI_COUNT] = {
        [BI_UP] = K_UP_ + 1, [BI_DOWN] = K_DOWN_ + 1, [BI_LEFT] = K_LEFT_ + 1, [BI_RIGHT] = K_RIGHT_ + 1, [BI_A] = K_A_ + 1,
        [BI_B] = K_B_ + 1, [BI_X] = K_X_ + 1, [BI_Y] = K_Y_ + 1, [BI_SELECT] = K_SELECT_ + 1, [BI_START] = K_START_ + 1,
        [BI_MENU] = K_MENU_ + 1, [BI_F1] = K_F1_ + 1, [BI_F2] = K_F2_ + 1, [BI_L3] = K_L3_ + 1, [BI_R3] = K_R3_ + 1};
    const UnitsIo io = {midi_count, midi_port_name, midi_send_to, play_midi};
    const char *data = getenv("QUARTET_DATA"), *w = getenv("QUARTET_WINDOWED");
    Uint32 drawn = 0, spent = 0, all = 0, logged = 0;
    int slow = 0;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) < 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    signal(SIGTERM, on_stop);
    signal(SIGINT, on_stop);
    SDL_ShowCursor(SDL_DISABLE);
    win = SDL_CreateWindow("Quartet", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, UI_W, UI_H,
                           SDL_WINDOW_SHOWN | (w && *w == '1' ? 0 : SDL_WINDOW_FULLSCREEN));
    if (!win) {
        fprintf(stderr, "window: %s\n", SDL_GetError());
        return 1;
    }
    make_screen(1);
    ui_loading(1);
    present();
    ui_loading(0);
    bi_init("QUARTET");
    bi_open_joysticks();
    units_init(&io);
    app_init(data && *data ? data : "data");
    snprintf(app.version, sizeof app.version, "%s", QUARTET_VERSION);
    fprintf(stderr, "quartet %s\n", QUARTET_VERSION);
    wake_type = SDL_RegisterEvents(1);
    if (wake_type == (Uint32)-1)
        wake_type = 0;
    midi_set_raw(raw, NULL);
    if (midi_start(NULL, NULL) < 0)
        fprintf(stderr, "midi: could not start\n");
    while (!app.quit && !stop) {
        SDL_Event e;
        Uint32 now;
        int got = SDL_WaitEventTimeout(&e, 5);
        for (; got; got = SDL_PollEvent(&e)) {
            BiEvent ev[8];
            int i, n;
            if (e.type == SDL_QUIT)
                stop = 1;
            else if (e.type == SDL_RENDER_TARGETS_RESET)
                remake = remake > 1 ? remake : 1;
            else if (e.type == SDL_RENDER_DEVICE_RESET)
                remake = 2;
            else if (e.type == SDL_JOYDEVICEADDED)
                bi_open_joysticks();
            n = bi_event(&e, ev, 8);
            for (i = 0; i < n; i++)
                if (ev[i].type == BI_EV_STICK)
                    app_stick(ev[i].stick, ev[i].x, ev[i].y);
                else if (ev[i].button >= 0 && KEY[ev[i].button])
                    app_key(KEY[ev[i].button] - 1, ev[i].down, SDL_GetTicks());
        }
        take();
        now = SDL_GetTicks();
        app_tick(now);
        updates(now);
        if (now - drawn >= 40) {              /* 25 a second; the leans go on between */
            drawn = now;
            present();
            now = SDL_GetTicks() - drawn;
            spent = now > spent ? now : spent;
            all += now;
            slow += now > 15;
            now += drawn;
        }
        if (now - logged > 10000) {
            logged = now;
            fprintf(stderr, "%u s: %d ports, %d SP-1s, screen %u ms in 10 s, slowest %u, %d over 15, %u MIDI out dropped%s\n", now / 1000, midi_count(),
                    units_count(), all, spent, slow, midi_dropped(), overrun ? ", MIDI in overran" : "");
            spent = all = 0;
            slow = 0;
            overrun = 0;
        }
    }
    play_let_go();                /* (or the SP-1s would hold on to them) */
    app_save();
    midi_stop();
    SDL_Quit();
    return app.news == NEW_IN ? RELAUNCH_STATUS : 0;      /* launch.sh starts the new version */
}
