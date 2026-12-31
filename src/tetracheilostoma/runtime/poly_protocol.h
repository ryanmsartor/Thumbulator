// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_POLY_PROTOCOL_H
#define TETRACHEILOSTOMA_POLY_PROTOCOL_H

#include <stdint.h>

enum { TETRACHEILOSTOMA_POLY_CHANNELS = 7, TETRACHEILOSTOMA_POLY_EVENT_SIZE = 24 };
typedef enum {
    TETRACHEILOSTOMA_POLY_RESET = 1,
    TETRACHEILOSTOMA_POLY_CONFIGURE,
    TETRACHEILOSTOMA_POLY_WRITE,
    TETRACHEILOSTOMA_POLY_MIXER
} tetracheilostoma_poly_operation;
typedef struct {
    uint64_t timestamp_ns;
    uint32_t operation, channel, value, tick_hz;
} tetracheilostoma_poly_event;

#endif
