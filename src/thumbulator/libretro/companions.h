// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_COMPANIONS_H
#define THUMBULATOR_FIRMWARE_COMPANIONS_H

#include "lfs2.h"

/* Copy supported companion files into the mounted game directory. */
int thumbulator_stage_companions(lfs2_t *fs, const char *host_dir,
                                const char *game_dir, const char *game_name, bool *preserved);

#endif
