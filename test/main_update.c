/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Quartet's update on its own, for test/update_test.sh:  build/quartet_update APP_DIR */
#include "update.h"

int main(int argc, char **argv)
{
    update_setup(&quartet_release);
    return update_main(argc, argv);
}
