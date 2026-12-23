// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_protocol.h"
#include <string.h>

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

bool thumbulator_process_start_size(const thumbulator_process_start *start, size_t *size)
{
    size_t name_length, total;
    if (start == NULL || size == NULL || start->name == NULL || start->name[0] == '\0' ||
        start->source == NULL || start->source_length > THUMBULATOR_PROCESS_MAX_START ||
        start->font_length > THUMBULATOR_PROCESS_MAX_START ||
        memchr(start->source, '\0', start->source_length) != NULL ||
        (start->font == NULL ? start->font_length != 0 :
         start->font_length == 0 || start->font_length % 5 != 0))
        return false;
    name_length = strlen(start->name);
    if (name_length >= THUMBULATOR_PROCESS_MAX_START) return false;
    total = THUMBULATOR_PROCESS_START_PREFIX + name_length + 1 + start->source_length + start->font_length;
    if (total > THUMBULATOR_PROCESS_MAX_START) return false;
    *size = total;
    return true;
}

bool thumbulator_process_start_write(const thumbulator_process_start *start, uint8_t *payload, size_t size)
{
    size_t required, name_length;
    if (payload == NULL || !thumbulator_process_start_size(start, &required) || size != required) return false;
    name_length = strlen(start->name) + 1;
    thumbulator_process_put_u32(payload, (uint32_t)name_length);
    thumbulator_process_put_u32(payload + 4, (uint32_t)start->source_length);
    thumbulator_process_put_u32(payload + 8, (uint32_t)start->font_length);
    memcpy(payload + THUMBULATOR_PROCESS_START_PREFIX, start->name, name_length);
    memcpy(payload + THUMBULATOR_PROCESS_START_PREFIX + name_length, start->source, start->source_length);
    if (start->font_length != 0)
        memcpy(payload + THUMBULATOR_PROCESS_START_PREFIX + name_length + start->source_length,
               start->font, start->font_length);
    return true;
}

bool thumbulator_process_start_read(const uint8_t *payload, size_t size, thumbulator_process_start *start)
{
    size_t name_length, source_length, font_length, data_length;
    const uint8_t *data;
    if (payload == NULL || start == NULL || size < THUMBULATOR_PROCESS_START_PREFIX ||
        size > THUMBULATOR_PROCESS_MAX_START) return false;
    name_length = thumbulator_process_get_u32(payload);
    source_length = thumbulator_process_get_u32(payload + 4);
    font_length = thumbulator_process_get_u32(payload + 8);
    data_length = size - THUMBULATOR_PROCESS_START_PREFIX;
    if (name_length < 2 || name_length > data_length ||
        source_length > data_length - name_length ||
        font_length != data_length - name_length - source_length || font_length % 5 != 0)
        return false;
    data = payload + THUMBULATOR_PROCESS_START_PREFIX;
    if (data[name_length - 1] != '\0' || memchr(data, '\0', name_length - 1) != NULL ||
        memchr(data + name_length, '\0', source_length) != NULL)
        return false;
    *start = (thumbulator_process_start){ (const char *)data, (const char *)data + name_length,
                                          source_length,
                                          font_length == 0 ? NULL : data + name_length + source_length,
                                          font_length };
    return true;
}
