// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_PROCESS_PROTOCOL_H
#define TETRACHEILOSTOMA_PROCESS_PROTOCOL_H

#include "framebuffer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    TETRACHEILOSTOMA_PROCESS_HEADER_SIZE = 8,
    TETRACHEILOSTOMA_PROCESS_MAX_START = 1024 * 1024,
    TETRACHEILOSTOMA_PROCESS_START_PREFIX = 44,
    TETRACHEILOSTOMA_PROCESS_START_MAGIC = 1, /* Invalid as a legacy name length. */
    TETRACHEILOSTOMA_PROCESS_PROTOCOL_VERSION = 14
};

typedef enum {
    TETRACHEILOSTOMA_PROCESS_START = 1,
    TETRACHEILOSTOMA_PROCESS_RESUME,
    TETRACHEILOSTOMA_PROCESS_FRAME,
    TETRACHEILOSTOMA_PROCESS_TONE,
    TETRACHEILOSTOMA_PROCESS_AUDIO,
    TETRACHEILOSTOMA_PROCESS_FINISH,
    TETRACHEILOSTOMA_PROCESS_BRIGHTNESS,
    TETRACHEILOSTOMA_PROCESS_CONTROL,
    TETRACHEILOSTOMA_PROCESS_POLY,
    TETRACHEILOSTOMA_PROCESS_LINK_SEND,
    TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE,
    TETRACHEILOSTOMA_PROCESS_LINK_STATUS,
    TETRACHEILOSTOMA_PROCESS_THREAD_STATUS
} tetracheilostoma_process_message;

enum { TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES = 128 };

void tetracheilostoma_process_put_u32(uint8_t *output, uint32_t value);
uint32_t tetracheilostoma_process_get_u32(const uint8_t *input);
/* Validate the type and length before allocating or processing a payload. */
bool tetracheilostoma_process_header_write(uint8_t *header, tetracheilostoma_process_message type, uint32_t length);
bool tetracheilostoma_process_header_read(const uint8_t *header, tetracheilostoma_process_message *type, uint32_t *length);

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t length;
} tetracheilostoma_process_file;

typedef struct {
    const char *name;
    const char *source;
    size_t source_length;
    const uint8_t *font;
    size_t font_length;
    const tetracheilostoma_process_file *files;
    size_t file_count;
    const char *filesystem_root;
    const char *filesystem_import_path;
    /* Set by the decoder; points to the validated serialized file table. */
    const uint8_t *file_table;
    size_t file_table_length;
    /* Zero-initialized start descriptors mask the editor emulator module. */
    bool expose_emulator_module;
    bool empty_font_fallback;
    bool link_connected;
    uint64_t random_seed;
} tetracheilostoma_process_start;

/* Start views borrow the payload; name is NUL-terminated, source is not. */
bool tetracheilostoma_process_start_size(const tetracheilostoma_process_start *start, size_t *size);
bool tetracheilostoma_process_start_write(const tetracheilostoma_process_start *start, uint8_t *payload, size_t size);
bool tetracheilostoma_process_start_read(const uint8_t *payload, size_t size, tetracheilostoma_process_start *start);
/* Decode one file from a worker-side start descriptor. */
bool tetracheilostoma_process_start_file(const tetracheilostoma_process_start *start, size_t index,
                                    tetracheilostoma_process_file *file);

typedef enum {
    TETRACHEILOSTOMA_PROCESS_READING,
    TETRACHEILOSTOMA_PROCESS_MESSAGE_READY,
    TETRACHEILOSTOMA_PROCESS_BAD_MESSAGE
} tetracheilostoma_process_read_status;

typedef struct {
    uint8_t header[TETRACHEILOSTOMA_PROCESS_HEADER_SIZE];
    size_t header_used;
    tetracheilostoma_process_message type;
    uint32_t length;
    size_t payload_used;
} tetracheilostoma_process_reader;

/* Feed consumes at most one message. Reset after a complete or invalid message.
 * The caller must supply the same payload buffer and capacity until reset. */
void tetracheilostoma_process_reader_reset(tetracheilostoma_process_reader *reader);
tetracheilostoma_process_read_status tetracheilostoma_process_reader_feed(tetracheilostoma_process_reader *reader,
                                                                uint8_t *payload, size_t capacity,
                                                                const uint8_t *data, size_t length,
                                                                size_t *consumed);

#endif
