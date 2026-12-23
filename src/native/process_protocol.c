// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_protocol.h"

void thumbulator_process_put_u32(uint8_t *output, uint32_t value)
{
    output[0] = (uint8_t)value;
    output[1] = (uint8_t)(value >> 8);
    output[2] = (uint8_t)(value >> 16);
    output[3] = (uint8_t)(value >> 24);
}

uint32_t thumbulator_process_get_u32(const uint8_t *input)
{
    return (uint32_t)input[0] | (uint32_t)input[1] << 8 |
           (uint32_t)input[2] << 16 | (uint32_t)input[3] << 24;
}

static bool valid_header(uint32_t type, uint32_t length)
{
    switch (type) {
    case THUMBULATOR_PROCESS_START:
        return length >= THUMBULATOR_PROCESS_START_PREFIX && length <= THUMBULATOR_PROCESS_MAX_START;
    case THUMBULATOR_PROCESS_RESUME:
    case THUMBULATOR_PROCESS_FINISH:
        return length == 4;
    case THUMBULATOR_PROCESS_FRAME:
        return length == THUMBY_FRAMEBUFFER_SIZE;
    case THUMBULATOR_PROCESS_TONE:
        return length == 9;
    default:
        return false;
    }
}

bool thumbulator_process_header_write(uint8_t *header, thumbulator_process_message type, uint32_t length)
{
    if (header == NULL || !valid_header((uint32_t)type, length)) return false;
    thumbulator_process_put_u32(header, (uint32_t)type);
    thumbulator_process_put_u32(header + 4, length);
    return true;
}

bool thumbulator_process_header_read(const uint8_t *header, thumbulator_process_message *type, uint32_t *length)
{
    uint32_t wire_type, wire_length;
    if (header == NULL || type == NULL || length == NULL) return false;
    wire_type = thumbulator_process_get_u32(header);
    wire_length = thumbulator_process_get_u32(header + 4);
    if (!valid_header(wire_type, wire_length)) return false;
    *type = (thumbulator_process_message)wire_type;
    *length = wire_length;
    return true;
}
