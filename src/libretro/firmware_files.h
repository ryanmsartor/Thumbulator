// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_FILES_H
#define THUMBULATOR_FIRMWARE_FILES_H

#include "rp2040.h"

/* Return an errno value; failures leave the destination unchanged. */
int thumbulator_read_bootrom(const char *path, uint8_t rom[RP2040_BOOTROM_SIZE]);

#endif
