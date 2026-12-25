/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The library: sounds kept on the Brick as text files, one unit's or a set of up to four. */
#pragma once
#include <stdio.h>
#include "units.h"

#define MAXSOUND 400
#define NAMELEN 13                /* 12 letters */
typedef struct { char name[NAMELEN]; int parts; } Sound;
typedef struct { uint8_t bank, cc, val; } Set;
#define MAXSET 130
extern Sound sound[MAXSOUND];
extern int nsound;

void sounds_init(const char *dir);                 /* reads what is there */
/* sel: 0 every unit here, 1..4 one. A set goes each part to its place; one sound goes to them all */
int sounds_play(int i, int sel);                   /* 0: could not be read */
int sounds_store(int i, int sel);                  /* over i; -1: a new one. Its number now, -1 failed */
int sounds_rename(int i, const char *to);          /* its number now, -1: taken, or not a name */
int sounds_delete(int i);
void sounds_starters(void);                        /* the ones it comes with, those not there */
int sounds_keys(Set *k);                           /* every number that makes a sound, in the order they must be sent; how many */
void sounds_call(int u, const char *name);         /* what the SP-1 plays is called that, till it gets something else */
void sounds_tick(void);                            /* sends what waits, a little at a time */
int sounds_busy(int u);
void sounds_swap(int a, int b);                    /* two units changed places */
const char *sounds_label(int u);                   /* the name of what a unit plays */
void sounds_kept(int u, int slot);                 /* its sound went into its slot: a slot's label from here */
const char *sounds_slot_label(int u, int slot);    /* "" not known */
void sounds_slot_forget(int u, int slot);          /* -1 all */
void sounds_slots_save(FILE *f);
void sounds_slots_load(const char *rest);
