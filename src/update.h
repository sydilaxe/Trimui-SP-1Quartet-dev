/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Self-update (brickio's appupdate): Quartet's release, its package, and the files that are the player's. main.c drives
 * it, app.c has its page. */
#pragma once
#include "appupdate.h"

#ifndef QUARTET_VERSION
#define QUARTET_VERSION "0.2.0"
#endif
extern const UpdateApp quartet_release;
