// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_protocol.h"
#include "worker_files.h"
#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int protocol_fd;

typedef struct {
    uint32_t buttons;
    unsigned poll_count;
} worker_context;

static bool parent_connected(void *context)
{
    worker_context *worker = context;
    struct pollfd fd = { protocol_fd, 0, 0 };
    int result;
    if (++worker->poll_count < 256) return true;
    worker->poll_count = 0;
    result = poll(&fd, 1, 0);
    if (result < 0 && errno != EINTR) {
        perror("thumbulator worker: poll protocol socket");
        _exit(1);
    }
    if (result > 0 && (fd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
        fputs("thumbulator worker: frontend disconnected\n", stderr);
        _exit(1);
    }
    return true;
}

static bool read_exact(void *data, size_t length)
{
    uint8_t *bytes = data;
    size_t done = 0;
    while (done < length) {
        ssize_t n = read(protocol_fd, bytes + done, length - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += (size_t)n;
    }
    return true;
}

static bool write_exact(const void *data, size_t length)
{
    const uint8_t *bytes = data;
    size_t done = 0;
    while (done < length) {
        ssize_t n = write(protocol_fd, bytes + done, length - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += (size_t)n;
    }
    return true;
}

static bool send_message(thumbulator_process_message type, const void *payload, uint32_t length)
{
    uint8_t header[THUMBULATOR_PROCESS_HEADER_SIZE];
    if (!thumbulator_process_header_write(header, type, length) ||
        !write_exact(header, sizeof(header))) return false;
    return write_exact(payload, length);
}

static bool receive_resume(worker_context *context)
{
    uint8_t header[THUMBULATOR_PROCESS_HEADER_SIZE], payload[4];
    thumbulator_process_message type;
    uint32_t length;
    if (!read_exact(header, sizeof(header)) ||
        !thumbulator_process_header_read(header, &type, &length) ||
        type != THUMBULATOR_PROCESS_RESUME ||
        !read_exact(payload, sizeof(payload))) return false;
    context->buttons = thumbulator_process_get_u32(payload);
    return (context->buttons & ~THUMBULATOR_BUTTON_ALL) == 0;
}

static bool present(void *context, const thumby_framebuffer *buffer)
{
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
    memcpy(payload, buffer->pixels, THUMBY_FRAMEBUFFER_SIZE);
    memcpy(payload + THUMBY_FRAMEBUFFER_SIZE, buffer->shading, THUMBY_FRAMEBUFFER_SIZE);
    return send_message(THUMBULATOR_PROCESS_FRAME, payload, sizeof(payload)) && receive_resume(context);
}

static bool buttons(void *context, uint32_t *value)
{
    *value = ((worker_context *)context)->buttons;
    return true;
}

static bool send_tone(bool stop, uint32_t frequency, uint32_t duration)
{
    uint8_t payload[9] = { 0 };
    payload[0] = stop;
    thumbulator_process_put_u32(payload + 1, frequency);
    thumbulator_process_put_u32(payload + 5, duration);
    return send_message(THUMBULATOR_PROCESS_TONE, payload, sizeof(payload));
}

static bool play_tone(void *context, uint32_t frequency, uint32_t duration)
{
    (void)context;
    return send_tone(false, frequency, duration);
}

static bool stop_tone(void *context)
{
    (void)context;
    return send_tone(true, 0, 0);
}

int main(void)
{
    uint8_t header[THUMBULATOR_PROCESS_HEADER_SIZE], result_bytes[4], *payload;
    thumbulator_process_message type;
    thumbulator_process_start start;
    thumbulator_native_status result;
    thumbulator_native_config config;
    thumbulator_native_font font_mappings[2];
    size_t font_mapping_count = 0;
    thumby_framebuffer framebuffer = { 0 };
    worker_context context = { 0 };
    uint32_t length;
    char game_directory[64] = { 0 };
    char import_path[512] = { 0 };
    int stage_error;
    int input;
    protocol_fd = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
    if (protocol_fd < 0) {
        perror("thumbulator worker: duplicate protocol socket");
        return 1;
    }
    input = open("/dev/null", O_RDONLY);
    if (input < 0) {
        perror("thumbulator worker: open /dev/null");
        return 1;
    }
    if (dup2(input, STDIN_FILENO) < 0) {
        perror("thumbulator worker: redirect stdin");
        close(input);
        return 1;
    }
    close(input);
    if (!read_exact(header, sizeof(header)) ||
        !thumbulator_process_header_read(header, &type, &length) || type != THUMBULATOR_PROCESS_START)
        return 1;
    payload = malloc(length);
    if (payload == NULL) return 1;
    if (!read_exact(payload, length)) {
        free(payload);
        return 1;
    }
    if (!thumbulator_process_start_read(payload, length, &start)) {
        fputs("thumbulator worker: invalid or incompatible startup payload\n", stderr);
        free(payload);
        return 1;
    }
    if (!receive_resume(&context)) {
        free(payload);
        return 1;
    }
    if (start.filesystem_root == NULL) {
        stage_error = thumbulator_worker_files_stage(&start, game_directory, sizeof(game_directory));
        if (stage_error != 0) {
            fprintf(stderr, "thumbulator worker: could not stage game files: %s\n", strerror(stage_error));
            result = THUMBULATOR_NATIVE_EXCEPTION;
            goto send_result;
        }
    }
    if (start.file_count != 0) {
        thumbulator_process_file file;
        if (!thumbulator_process_start_file(&start, 0, &file)) {
            thumbulator_worker_files_remove(&start, game_directory);
            result = THUMBULATOR_NATIVE_EXCEPTION;
            goto send_result;
        }
        {
            const char *slash = strrchr(file.name, '/');
            if (slash != NULL) {
                size_t directory_length = (size_t)(slash - file.name);
                if (directory_length + 2 > sizeof(import_path)) {
                    thumbulator_worker_files_remove(&start, game_directory);
                    result = THUMBULATOR_NATIVE_EXCEPTION;
                    goto send_result;
                }
                import_path[0] = '/';
                memcpy(import_path + 1, file.name, directory_length);
                import_path[directory_length + 1] = '\0';
            }
        }
    }
    for (size_t i = 0; i < start.file_count; ++i) {
        thumbulator_process_file file;
        if (!thumbulator_process_start_file(&start, i, &file)) {
            thumbulator_worker_files_remove(&start, game_directory);
            result = THUMBULATOR_NATIVE_EXCEPTION;
            goto send_result;
        }
        if (strcmp(file.name, "lib/font3x5.bin") == 0 || strcmp(file.name, "lib/font8x8.bin") == 0) {
            const char *path = strcmp(file.name, "lib/font3x5.bin") == 0 ?
                               "/lib/font3x5.bin" : "/lib/font8x8.bin";
            font_mappings[font_mapping_count++] = (thumbulator_native_font){
                .path = path, .data = file.data, .length = file.length
            };
            if (font_mapping_count == sizeof(font_mappings) / sizeof(font_mappings[0])) break;
        }
    }
    config = (thumbulator_native_config){ .framebuffer = &framebuffer, .present = present, .buttons = buttons,
                                         .context = &context, .poll = parent_connected, .default_font = start.font,
                                         .default_font_length = start.font_length,
                                         .fonts = font_mappings, .font_count = font_mapping_count,
                                         .play_tone = play_tone,
                                         .stop_tone = stop_tone,
                                         .filesystem_root = start.filesystem_root != NULL ? start.filesystem_root :
                                                            game_directory[0] == '\0' ? NULL : game_directory,
                                         .filesystem_import_path = start.filesystem_import_path != NULL ?
                                                                   start.filesystem_import_path :
                                                                   import_path[0] == '\0' ? NULL : import_path };
    result = thumbulator_native_run_source(&config, start.name, start.source, start.source_length);
    thumbulator_worker_files_remove(&start, game_directory);
send_result:
    free(payload);
    thumbulator_process_put_u32(result_bytes, (uint32_t)result);
    return send_message(THUMBULATOR_PROCESS_FINISH, result_bytes, sizeof(result_bytes)) ? 0 : 1;
}
