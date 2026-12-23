// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_protocol.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    uint8_t header[THUMBULATOR_PROCESS_HEADER_SIZE];
    thumbulator_process_message type;
    uint32_t length;
    thumbulator_process_put_u32(header, UINT32_C(0x12345678));
    CHECK(header[0] == 0x78 && header[1] == 0x56 && header[2] == 0x34 && header[3] == 0x12);
    CHECK(thumbulator_process_get_u32(header) == UINT32_C(0x12345678));
    CHECK(thumbulator_process_header_write(header, THUMBULATOR_PROCESS_FRAME, THUMBY_FRAMEBUFFER_SIZE));
    CHECK(thumbulator_process_header_read(header, &type, &length));
    CHECK(type == THUMBULATOR_PROCESS_FRAME && length == THUMBY_FRAMEBUFFER_SIZE);
    CHECK(!thumbulator_process_header_write(header, THUMBULATOR_PROCESS_FRAME, THUMBY_FRAMEBUFFER_SIZE - 1));
    CHECK(!thumbulator_process_header_write(header, THUMBULATOR_PROCESS_START, THUMBULATOR_PROCESS_MAX_START + 1));
    CHECK(thumbulator_process_header_write(header, THUMBULATOR_PROCESS_START, THUMBULATOR_PROCESS_START_PREFIX));
    thumbulator_process_put_u32(header, 99);
    CHECK(!thumbulator_process_header_read(header, &type, &length));
    thumbulator_process_put_u32(header, THUMBULATOR_PROCESS_TONE);
    thumbulator_process_put_u32(header + 4, 8);
    CHECK(!thumbulator_process_header_read(header, &type, &length));
    {
        static const uint8_t font[] = { 1, 2, 3, 4, 5 };
        const thumbulator_process_start start = { "game.py", "x=1", 3, font, sizeof(font) };
        thumbulator_process_start decoded;
        uint8_t payload[64];
        size_t size;
        CHECK(thumbulator_process_start_size(&start, &size));
        CHECK(thumbulator_process_start_write(&start, payload, size));
        CHECK(thumbulator_process_start_read(payload, size, &decoded));
        CHECK(strcmp(decoded.name, start.name) == 0 && decoded.source_length == 3 &&
              memcmp(decoded.source, "x=1", 3) == 0 && decoded.font_length == 5 &&
              memcmp(decoded.font, font, 5) == 0);
        CHECK(!thumbulator_process_start_read(payload, size - 1, &decoded));
        payload[THUMBULATOR_PROCESS_START_PREFIX] = 0;
        CHECK(!thumbulator_process_start_read(payload, size, &decoded));
        CHECK(!thumbulator_process_start_write(&start, payload, size - 1));
    }
    return 0;
}
