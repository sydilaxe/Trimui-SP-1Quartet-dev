/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Scenes: all the SP-1s as they are, kept, and the way from here to one of them. */
#pragma once
#include "sounds.h"
#include "units.h"

#define NSCENE 8
#define NTIME 9
typedef struct { int mask; char name[NU][NAMELEN]; } Scene;    /* the places it has something for, and what that was called */
typedef struct {
    int to;                       /* the scene, -1 none */
    float at;                     /* 0..1 of the way there */
    int time;                     /* which of scene_time[] */
} Morph;
extern Scene scene[NSCENE];
extern Morph morph;
extern const char *const time_name[NTIME];         /* the last: only by hand */

void scenes_init(const char *dir);
int scenes_store(int i);                           /* 0: not all heard yet, or the card would not */
int scenes_delete(int i);
int scenes_go(int i);                              /* how many SP-1s set out; 0: none */
/* push: -1..1, the stick's: along or back, faster the further. What a hand moves on the way stays where the hand has it */
void scenes_tick(float push);
float scenes_between(int u, int bank, int cc);     /* what is left over between two steps, as a lean */
void scenes_drop(int u);                           /* this SP-1 has been given something else */
void scenes_swap(int a, int b);
