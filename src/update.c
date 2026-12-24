/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "update.h"

#include <string.h>

/* the sounds and settings, the logs, and the switch that leaves MustardOS's idle alone */
static int mine(const char *rel, int exists)
{
    return !strncmp(rel, "data/", 5) || !strcmp(rel, "log.txt") || !strcmp(rel, "sysinfo.txt") || !strcmp(rel, "no_keep_awake");
}

const UpdateApp quartet_release = {
    .repo = "sydilaxe/Trimui-SP-1Quartet-dev",
    .version = QUARTET_VERSION,
    .asset = "Quartet-mustardos.muxapp",
    .folder = "Quartet/",
    .binary = "quartet",
    .api_env = "QUARTET_UPDATE_API",
    .mine = mine,
};
