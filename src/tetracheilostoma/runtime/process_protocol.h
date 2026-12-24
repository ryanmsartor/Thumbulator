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
    THUMBULATOR_PROCESS_START_PREFIX = 32,
    THUMBULATOR_PROCESS_START_MAGIC = 1, /* Invalid as a legacy name length. */
    THUMBULATOR_PROCESS_PROTOCOL_VERSION = 4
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
    const uint8_t *data;
    size_t length;
} thumbulator_process_file;

typedef struct {
    const char *name;
    const char *source;
    size_t source_length;
    const uint8_t *font;
    size_t font_length;
    const thumbulator_process_file *files;
    size_t file_count;
    const char *filesystem_root;
    const char *filesystem_import_path;
    /* Set by the decoder; points to the validated serialized file table. */
    const uint8_t *file_table;
    size_t file_table_length;
} thumbulator_process_start;

/* Start views borrow the payload; name is NUL-terminated, source is not. */
bool thumbulator_process_start_size(const thumbulator_process_start *start, size_t *size);
bool thumbulator_process_start_write(const thumbulator_process_start *start, uint8_t *payload, size_t size);
bool thumbulator_process_start_read(const uint8_t *payload, size_t size, thumbulator_process_start *start);
/* Decode one file from a worker-side start descriptor. */
bool thumbulator_process_start_file(const thumbulator_process_start *start, size_t index,
                                    thumbulator_process_file *file);

typedef enum {
    THUMBULATOR_PROCESS_READING,
    THUMBULATOR_PROCESS_MESSAGE_READY,
    THUMBULATOR_PROCESS_BAD_MESSAGE
} thumbulator_process_read_status;

typedef struct {
    uint8_t header[THUMBULATOR_PROCESS_HEADER_SIZE];
    size_t header_used;
    thumbulator_process_message type;
    uint32_t length;
    size_t payload_used;
} thumbulator_process_reader;

/* Feed consumes at most one message. Reset after a complete or invalid message.
 * The caller must supply the same payload buffer and capacity until reset. */
void thumbulator_process_reader_reset(thumbulator_process_reader *reader);
thumbulator_process_read_status thumbulator_process_reader_feed(thumbulator_process_reader *reader,
                                                                uint8_t *payload, size_t capacity,
                                                                const uint8_t *data, size_t length,
                                                                size_t *consumed);

#endif
