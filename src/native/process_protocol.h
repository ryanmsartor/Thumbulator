// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_PROCESS_PROTOCOL_H
#define THUMBULATOR_NATIVE_PROCESS_PROTOCOL_H

#include "framebuffer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    THUMBULATOR_PROCESS_HEADER_SIZE = 8,
    THUMBULATOR_PROCESS_MAX_START = 1024 * 1024,
    THUMBULATOR_PROCESS_START_PREFIX = 12
};

typedef enum {
    THUMBULATOR_PROCESS_START = 1,
    THUMBULATOR_PROCESS_RESUME,
    THUMBULATOR_PROCESS_FRAME,
    THUMBULATOR_PROCESS_TONE,
    THUMBULATOR_PROCESS_FINISH
} thumbulator_process_message;

void thumbulator_process_put_u32(uint8_t *output, uint32_t value);
uint32_t thumbulator_process_get_u32(const uint8_t *input);
/* Validate the type and length before allocating or processing a payload. */
bool thumbulator_process_header_write(uint8_t *header, thumbulator_process_message type, uint32_t length);
bool thumbulator_process_header_read(const uint8_t *header, thumbulator_process_message *type, uint32_t *length);

typedef struct {
    const char *name;
    const char *source;
    size_t source_length;
    const uint8_t *font;
    size_t font_length;
} thumbulator_process_start;

/* Start views borrow the payload; name is NUL-terminated, source is not. */
bool thumbulator_process_start_size(const thumbulator_process_start *start, size_t *size);
bool thumbulator_process_start_write(const thumbulator_process_start *start, uint8_t *payload, size_t size);
bool thumbulator_process_start_read(const uint8_t *payload, size_t size, thumbulator_process_start *start);

#endif
