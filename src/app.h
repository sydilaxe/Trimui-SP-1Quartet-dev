/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The app: its pages and what each button does there. No SDL: main.c gives it the buttons, ui.c draws it. */
#pragma once
#include <stdint.h>
#include "params.h"
#include "play.h"
#include "sounds.h"
#include "units.h"

/* the front panel. (The first eight in padnav's order) */
enum { K_UP_, K_DOWN_, K_LEFT_, K_RIGHT_, K_A_, K_B_, K_X_, K_Y_, K_SELECT_, K_START_, K_MENU_, K_F1_, K_F2_, K_L3_, K_R3_, NKEY };
enum { V_MAIN, V_DEEP, V_MENU, V_SOUNDS, V_MACROS, V_SETUP, V_NAME, V_UPDATE, V_SCENES };
enum { NEW_NONE, NEW_CHECKING, NEW_CURRENT, NEW_THERE, NEW_NO_CHECK, NEW_COMING, NEW_IN, NEW_FAILED };   /* (appupdate.h's) */
enum { ASK_NOTHING, ASK_CHECK, ASK_INSTALL };

typedef struct {
    int view;
    int sel;                      /* 0 every SP-1, 1..4 one */
    int item;                     /* the front page's line: main_item[] */
    int col, row, top;            /* the deep page: 0 the unit, 1..4 its voices; deep_row[] */
    int menu;
    int srow, stop;               /* sounds: the four slots, the reset, "new", then the library */
    int mac, mrow, mcol;          /* macros: which; 0 its value, 1..4 its targets; the target's column */
    int scene;                    /* scenes: which */
    int trow, ttop;               /* setup */
    char name[NAMELEN];
    int name_i, name_at;
    int sure;                     /* what the same button again would do for good; 0 nothing */
    uint32_t sure_until;
    char say[80];
    uint32_t say_until;
    int quit;
    int news, news_at, ask;       /* a newer version: how that stands, how much of it is here (%); what main.c is to do */
    char version[32], newer[32], why[200];
    uint32_t now;
} App;
extern App app;

#define NMAIN 15
enum { MENU_SOUNDS, MENU_SCENES, MENU_MACROS, MENU_SETUP, MENU_SYNTH, MENU_SELF, MENU_KEYS_OFF, MENU_UPDATE, MENU_QUIT, NMENU };
extern const uint8_t main_item[NMAIN][2];     /* a param, and its column */
#define NDEEP (NPARAM)
extern const uint8_t deep_row[NDEEP];
extern const char *const menu_name[NMENU];
enum { S_SLOTS = 0, S_RESET = 4, S_NEW = 5, S_LIB = 6 };
enum { T_LAYOUT, T_RANGE, T_GLIDE, T_KEYS, T_PLAY, T_BIND, NSETUP = T_BIND + NBIND };

void app_init(const char *data);              /* the folder its files are in */
void app_key(int key, int down, uint32_t now);
void app_stick(int s, float x, float y);
void app_tick(uint32_t now);                  /* often; does its work every TICK_MS */
void app_save(void);
int app_offer(void);                          /* show that there is an update, unless something is going on; 1: shown */
int app_synth(void);                          /* is what is chosen (the first of it) played as a synth? */
int app_self(void);                           /* does it play by itself? */
int app_one(void);                            /* the unit the numbers shown are from (0..3), -1 none */
