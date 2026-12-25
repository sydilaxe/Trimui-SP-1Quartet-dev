/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The screen, after the SP-1's own face: four of them side by side, and a panel over them for the deep pages. */
#pragma once
#include <stdint.h>
#define UI_W 1024
#define UI_H 768
typedef struct { int x, y, w, h; } UiRect;
#define UI_RECTS 384                          /* at most */
/* ARGB, opaque; stride in pixels. px still holds what it was last given: only what changed since is drawn, and how many
 * rectangles that was is returned, with them in out (unless NULL) */
int ui_draw(uint32_t *px, int stride, UiRect *out);
void ui_loading(int on);                      /* on: the loading screen in place of the page */
void ui_all(void);                            /* the next one draws everything */
