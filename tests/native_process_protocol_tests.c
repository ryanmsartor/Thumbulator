// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_protocol.h"
#include <stdio.h>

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
    return 0;
}
