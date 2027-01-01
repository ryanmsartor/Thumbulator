// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_protocol.h"
#include "poly_protocol.h"
#include <string.h>

void tetracheilostoma_process_put_u32(uint8_t *output, uint32_t value)
{
    output[0] = (uint8_t)value;
    output[1] = (uint8_t)(value >> 8);
    output[2] = (uint8_t)(value >> 16);
    output[3] = (uint8_t)(value >> 24);
}

uint32_t tetracheilostoma_process_get_u32(const uint8_t *input)
{
    return (uint32_t)input[0] | (uint32_t)input[1] << 8 |
           (uint32_t)input[2] << 16 | (uint32_t)input[3] << 24;
}

static bool valid_header(uint32_t type, uint32_t length)
{
    switch (type) {
    case TETRACHEILOSTOMA_PROCESS_START:
        return length >= TETRACHEILOSTOMA_PROCESS_START_PREFIX && length <= TETRACHEILOSTOMA_PROCESS_MAX_START;
    case TETRACHEILOSTOMA_PROCESS_RESUME:
        return length == 4 || length == 8;
    case TETRACHEILOSTOMA_PROCESS_CONTROL:
        return length == 8;
    case TETRACHEILOSTOMA_PROCESS_POLY:
        return length == TETRACHEILOSTOMA_POLY_EVENT_SIZE;
    case TETRACHEILOSTOMA_PROCESS_FINISH:
        return length == 4;
    case TETRACHEILOSTOMA_PROCESS_FRAME:
        return length == THUMBY_FRAMEBUFFER_2BPP_SIZE;
    case TETRACHEILOSTOMA_PROCESS_TONE:
        return length == 9;
    case TETRACHEILOSTOMA_PROCESS_BRIGHTNESS:
        return length == 1;
    case TETRACHEILOSTOMA_PROCESS_AUDIO:
        return length >= 2 && length <= TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES * 2 && length % 2 == 0;
    case TETRACHEILOSTOMA_PROCESS_LINK_SEND:
    case TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE:
        return length <= 512;
    case TETRACHEILOSTOMA_PROCESS_LINK_STATUS:
        return length == 1;
    case TETRACHEILOSTOMA_PROCESS_THREAD_STATUS:
        return length == 4;
    default:
        return false;
    }
}

static bool valid_file_name(const char *name)
{
    const char *segment = name, *cursor;
    if (name == NULL || name[0] == '\0' || name[0] == '/') return false;
    for (cursor = name;; ++cursor) {
        unsigned char value = (unsigned char)*cursor;
        if (value == '\\' || (value < 0x20 && value != 0) || value == 0x7f) return false;
        if (value == '/' || value == '\0') {
            size_t length = (size_t)(cursor - segment);
            if (length == 0 || (length == 1 && segment[0] == '.') ||
                (length == 2 && segment[0] == '.' && segment[1] == '.')) return false;
            if (value == '\0') return true;
            segment = cursor + 1;
        }
    }
}

bool tetracheilostoma_process_header_write(uint8_t *header, tetracheilostoma_process_message type, uint32_t length)
{
    if (header == NULL || !valid_header((uint32_t)type, length)) return false;
    tetracheilostoma_process_put_u32(header, (uint32_t)type);
    tetracheilostoma_process_put_u32(header + 4, length);
    return true;
}

bool tetracheilostoma_process_header_read(const uint8_t *header, tetracheilostoma_process_message *type, uint32_t *length)
{
    uint32_t wire_type, wire_length;
    if (header == NULL || type == NULL || length == NULL) return false;
    wire_type = tetracheilostoma_process_get_u32(header);
    wire_length = tetracheilostoma_process_get_u32(header + 4);
    if (!valid_header(wire_type, wire_length)) return false;
    *type = (tetracheilostoma_process_message)wire_type;
    *length = wire_length;
    return true;
}

bool tetracheilostoma_process_start_size(const tetracheilostoma_process_start *start, size_t *size)
{
    size_t name_length, root_length, import_length, total, i;
    if (start == NULL || size == NULL || start->name == NULL || start->name[0] == '\0' ||
        start->source == NULL || start->source_length > TETRACHEILOSTOMA_PROCESS_MAX_START ||
        start->font_length > TETRACHEILOSTOMA_PROCESS_MAX_START ||
        memchr(start->source, '\0', start->source_length) != NULL ||
        (start->font == NULL ? start->font_length != 0 :
         start->font_length == 0 || start->font_length % 5 != 0) ||
        (start->file_count != 0 && start->files == NULL) || start->file_count > UINT32_MAX ||
        (start->filesystem_root != NULL &&
         (start->filesystem_root[0] != '/' || start->file_count != 0)) ||
        (start->filesystem_import_path != NULL &&
         (start->filesystem_import_path[0] != '/' || !valid_file_name(start->filesystem_import_path + 1) ||
          start->filesystem_root == NULL || start->file_count != 0)))
        return false;
    name_length = strlen(start->name);
    if (name_length >= TETRACHEILOSTOMA_PROCESS_MAX_START) return false;
    root_length = start->filesystem_root == NULL ? 0 : strlen(start->filesystem_root) + 1;
    import_length = start->filesystem_import_path == NULL ? 0 : strlen(start->filesystem_import_path) + 1;
    total = TETRACHEILOSTOMA_PROCESS_START_PREFIX + name_length + 1 + start->source_length + start->font_length;
    if (total > TETRACHEILOSTOMA_PROCESS_MAX_START) return false;
    if (root_length > TETRACHEILOSTOMA_PROCESS_MAX_START - total) return false;
    total += root_length;
    if (import_length > TETRACHEILOSTOMA_PROCESS_MAX_START - total) return false;
    total += import_length;
    for (i = 0; i < start->file_count; ++i) {
        const tetracheilostoma_process_file *file = &start->files[i];
        size_t file_name_length;
        if (!valid_file_name(file->name) || file->data == NULL ||
            file->length > TETRACHEILOSTOMA_PROCESS_MAX_START)
            return false;
        file_name_length = strlen(file->name) + 1;
        if (file_name_length > TETRACHEILOSTOMA_PROCESS_MAX_START - 8 ||
            file->length > TETRACHEILOSTOMA_PROCESS_MAX_START - 8 - file_name_length ||
            total > TETRACHEILOSTOMA_PROCESS_MAX_START - 8 - file_name_length - file->length)
            return false;
        total += 8 + file_name_length + file->length;
    }
    if (total > TETRACHEILOSTOMA_PROCESS_MAX_START) return false;
    *size = total;
    return true;
}

bool tetracheilostoma_process_start_write(const tetracheilostoma_process_start *start, uint8_t *payload, size_t size)
{
    size_t required, name_length, offset, i;
    if (payload == NULL || !tetracheilostoma_process_start_size(start, &required) || size != required) return false;
    name_length = strlen(start->name) + 1;
    tetracheilostoma_process_put_u32(payload, TETRACHEILOSTOMA_PROCESS_START_MAGIC);
    tetracheilostoma_process_put_u32(payload + 4, TETRACHEILOSTOMA_PROCESS_PROTOCOL_VERSION);
    tetracheilostoma_process_put_u32(payload + 8, (uint32_t)name_length);
    tetracheilostoma_process_put_u32(payload + 12, (uint32_t)start->source_length);
    tetracheilostoma_process_put_u32(payload + 16, (uint32_t)start->font_length);
    tetracheilostoma_process_put_u32(payload + 20, (uint32_t)start->file_count);
    tetracheilostoma_process_put_u32(payload + 24, start->filesystem_root == NULL ? 0 :
                               (uint32_t)(strlen(start->filesystem_root) + 1));
    tetracheilostoma_process_put_u32(payload + 28, start->filesystem_import_path == NULL ? 0 :
                               (uint32_t)(strlen(start->filesystem_import_path) + 1));
    tetracheilostoma_process_put_u32(payload + 32,
        (start->expose_emulator_module ? UINT32_C(1) : 0) |
        (start->empty_font_fallback ? UINT32_C(2) : 0) |
        (start->link_connected ? UINT32_C(4) : 0));
    tetracheilostoma_process_put_u32(payload + 36, (uint32_t)start->random_seed);
    tetracheilostoma_process_put_u32(payload + 40, (uint32_t)(start->random_seed >> 32));
    memcpy(payload + TETRACHEILOSTOMA_PROCESS_START_PREFIX, start->name, name_length);
    offset = TETRACHEILOSTOMA_PROCESS_START_PREFIX + name_length;
    memcpy(payload + offset, start->source, start->source_length);
    offset += start->source_length;
    if (start->font_length != 0)
        memcpy(payload + offset, start->font, start->font_length);
    offset += start->font_length;
    if (start->filesystem_root != NULL) {
        size_t root_length = strlen(start->filesystem_root) + 1;
        memcpy(payload + offset, start->filesystem_root, root_length);
        offset += root_length;
    }
    if (start->filesystem_import_path != NULL) {
        size_t import_length = strlen(start->filesystem_import_path) + 1;
        memcpy(payload + offset, start->filesystem_import_path, import_length);
        offset += import_length;
    }
    for (i = 0; i < start->file_count; ++i) {
        size_t file_name_length = strlen(start->files[i].name) + 1;
        tetracheilostoma_process_put_u32(payload + offset, (uint32_t)file_name_length);
        tetracheilostoma_process_put_u32(payload + offset + 4, (uint32_t)start->files[i].length);
        memcpy(payload + offset + 8, start->files[i].name, file_name_length);
        memcpy(payload + offset + 8 + file_name_length, start->files[i].data, start->files[i].length);
        offset += 8 + file_name_length + start->files[i].length;
    }
    return true;
}

bool tetracheilostoma_process_start_read(const uint8_t *payload, size_t size, tetracheilostoma_process_start *start)
{
    size_t name_length, source_length, font_length, root_length, import_length, data_length, offset, i;
    uint32_t file_count;
    const uint8_t *data;
    if (payload == NULL || start == NULL || size < TETRACHEILOSTOMA_PROCESS_START_PREFIX ||
        size > TETRACHEILOSTOMA_PROCESS_MAX_START) return false;
    if (tetracheilostoma_process_get_u32(payload) != TETRACHEILOSTOMA_PROCESS_START_MAGIC ||
        tetracheilostoma_process_get_u32(payload + 4) != TETRACHEILOSTOMA_PROCESS_PROTOCOL_VERSION) return false;
    name_length = tetracheilostoma_process_get_u32(payload + 8);
    source_length = tetracheilostoma_process_get_u32(payload + 12);
    font_length = tetracheilostoma_process_get_u32(payload + 16);
    file_count = tetracheilostoma_process_get_u32(payload + 20);
    root_length = tetracheilostoma_process_get_u32(payload + 24);
    import_length = tetracheilostoma_process_get_u32(payload + 28);
    if ((tetracheilostoma_process_get_u32(payload + 32) & ~UINT32_C(7)) != 0) return false;
    data_length = size - TETRACHEILOSTOMA_PROCESS_START_PREFIX;
    data = payload + TETRACHEILOSTOMA_PROCESS_START_PREFIX;
    if (name_length < 2 || name_length > data_length || source_length > data_length - name_length ||
        font_length > data_length - name_length - source_length || font_length % 5 != 0 ||
        root_length > data_length - name_length - source_length - font_length ||
        (root_length != 0 && (root_length < 2 || data[name_length + source_length + font_length] != '/' ||
                              file_count != 0)) ||
        import_length > data_length - name_length - source_length - font_length - root_length ||
        (import_length != 0 && (import_length < 2 || root_length == 0 || file_count != 0 ||
          data[name_length + source_length + font_length + root_length] != '/')))
        return false;
    if (data[name_length - 1] != '\0' || memchr(data, '\0', name_length - 1) != NULL ||
        memchr(data + name_length, '\0', source_length) != NULL)
        return false;
    offset = name_length + source_length + font_length + root_length + import_length;
    if (root_length != 0 &&
        (data[name_length + source_length + font_length + root_length - 1] != '\0' ||
         memchr(data + name_length + source_length + font_length, '\0', root_length - 1) != NULL))
        return false;
    if (import_length != 0 &&
        (data[name_length + source_length + font_length + root_length + import_length - 1] != '\0' ||
         memchr(data + name_length + source_length + font_length + root_length, '\0', import_length - 1) != NULL ||
         !valid_file_name((const char *)data + name_length + source_length + font_length + root_length + 1)))
        return false;
    for (i = 0; i < file_count; ++i) {
        size_t file_name_length, file_length;
        if (offset > data_length || data_length - offset < 8) return false;
        file_name_length = tetracheilostoma_process_get_u32(data + offset);
        file_length = tetracheilostoma_process_get_u32(data + offset + 4);
        if (file_name_length < 2 ||
            file_name_length > data_length - offset - 8 ||
            file_length > data_length - offset - 8 - file_name_length)
            return false;
        if (data[offset + 8 + file_name_length - 1] != '\0' ||
            memchr(data + offset + 8, '\0', file_name_length - 1) != NULL ||
            !valid_file_name((const char *)data + offset + 8))
            return false;
        offset += 8 + file_name_length + file_length;
    }
    if (offset != data_length) return false;
    *start = (tetracheilostoma_process_start){
        .name = (const char *)data,
        .source = (const char *)data + name_length,
        .source_length = source_length,
        .font = font_length == 0 ? NULL : data + name_length + source_length,
        .font_length = font_length,
        .file_count = file_count,
        .filesystem_root = root_length == 0 ? NULL :
                           (const char *)data + name_length + source_length + font_length,
        .filesystem_import_path = import_length == 0 ? NULL :
                                  (const char *)data + name_length + source_length + font_length + root_length,
        .file_table = data + name_length + source_length + font_length + root_length + import_length,
        .file_table_length = data_length - name_length - source_length - font_length - root_length - import_length,
        .expose_emulator_module = (tetracheilostoma_process_get_u32(payload + 32) & UINT32_C(1)) != 0,
        .empty_font_fallback = (tetracheilostoma_process_get_u32(payload + 32) & UINT32_C(2)) != 0,
        .link_connected = (tetracheilostoma_process_get_u32(payload + 32) & UINT32_C(4)) != 0,
        .random_seed = (uint64_t)tetracheilostoma_process_get_u32(payload + 36) |
                       (uint64_t)tetracheilostoma_process_get_u32(payload + 40) << 32
    };
    return true;
}

bool tetracheilostoma_process_start_file(const tetracheilostoma_process_start *start, size_t index,
                                    tetracheilostoma_process_file *file)
{
    size_t offset = 0, i;
    if (start == NULL || file == NULL || index >= start->file_count || start->file_table == NULL) return false;
    for (i = 0; i <= index; ++i) {
        size_t name_length, length;
        if (offset > start->file_table_length || start->file_table_length - offset < 8) return false;
        name_length = tetracheilostoma_process_get_u32(start->file_table + offset);
        length = tetracheilostoma_process_get_u32(start->file_table + offset + 4);
        if (name_length < 2 || name_length > start->file_table_length - offset - 8 ||
            length > start->file_table_length - offset - 8 - name_length) return false;
        if (i == index) {
            *file = (tetracheilostoma_process_file){
                (const char *)start->file_table + offset + 8,
                start->file_table + offset + 8 + name_length,
                length
            };
            return true;
        }
        offset += 8 + name_length + length;
    }
    return false;
}

void tetracheilostoma_process_reader_reset(tetracheilostoma_process_reader *reader)
{
    if (reader != NULL) memset(reader, 0, sizeof(*reader));
}

tetracheilostoma_process_read_status tetracheilostoma_process_reader_feed(tetracheilostoma_process_reader *reader,
                                                                uint8_t *payload, size_t capacity,
                                                                const uint8_t *data, size_t length,
                                                                size_t *consumed)
{
    size_t count;
    if (reader == NULL || payload == NULL || (data == NULL && length != 0) || consumed == NULL ||
        reader->header_used > TETRACHEILOSTOMA_PROCESS_HEADER_SIZE || reader->payload_used > reader->length)
        return TETRACHEILOSTOMA_PROCESS_BAD_MESSAGE;
    *consumed = 0;
    if (reader->header_used < TETRACHEILOSTOMA_PROCESS_HEADER_SIZE) {
        count = TETRACHEILOSTOMA_PROCESS_HEADER_SIZE - reader->header_used;
        if (count > length) count = length;
        if (count != 0) memcpy(reader->header + reader->header_used, data, count);
        reader->header_used += count;
        *consumed += count;
        if (reader->header_used < TETRACHEILOSTOMA_PROCESS_HEADER_SIZE) return TETRACHEILOSTOMA_PROCESS_READING;
        if (!tetracheilostoma_process_header_read(reader->header, &reader->type, &reader->length) ||
            reader->length > capacity)
            return TETRACHEILOSTOMA_PROCESS_BAD_MESSAGE;
    }
    if (reader->length > capacity) return TETRACHEILOSTOMA_PROCESS_BAD_MESSAGE;
    count = reader->length - reader->payload_used;
    if (count > length - *consumed) count = length - *consumed;
    if (count != 0) memcpy(payload + reader->payload_used, data + *consumed, count);
    reader->payload_used += count;
    *consumed += count;
    return reader->payload_used == reader->length ? TETRACHEILOSTOMA_PROCESS_MESSAGE_READY : TETRACHEILOSTOMA_PROCESS_READING;
}
