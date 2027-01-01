// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_protocol.h"
#include "worker_files.h"
#include "usermods/vm_hook/vm_hook.h"
#include "runtime.h"
#include "worker_clock.h"
#include "polysynth_identity.h"
#include "ssd1306grey_identity.h"
#include "dualplane_identity.h"
#include "assets.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int protocol_fd;
static pthread_mutex_t protocol_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t control_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t control_ready = PTHREAD_COND_INITIALIZER;
static bool resume_pending;
static uint8_t audio_samples[TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES * 2];
static size_t audio_sample_count;

enum {
    TETRACHEILOSTOMA_LINK_MAX_PAYLOAD = 512,
    TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY = 8
};
static pthread_mutex_t link_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint8_t link_queue[TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY]
                          [TETRACHEILOSTOMA_LINK_MAX_PAYLOAD];
static size_t link_lengths[TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY];
static size_t link_head, link_count;
static atomic_bool link_connected;
static atomic_uint thread_count;

typedef struct {
    atomic_uint buttons;
} worker_context;

static bool read_exact(void *data, size_t length);

static void *control_loop(void *opaque)
{
    uint8_t header[TETRACHEILOSTOMA_PROCESS_HEADER_SIZE];
    uint8_t payload[TETRACHEILOSTOMA_LINK_MAX_PAYLOAD];
    tetracheilostoma_process_message type;
    uint32_t length, rate, buttons;
    worker_context *context = opaque;
    for (;;) {
        if (!read_exact(header, sizeof(header)) ||
            !tetracheilostoma_process_header_read(header, &type, &length) ||
            (type != TETRACHEILOSTOMA_PROCESS_CONTROL &&
             type != TETRACHEILOSTOMA_PROCESS_RESUME &&
             type != TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE &&
             type != TETRACHEILOSTOMA_PROCESS_LINK_STATUS) ||
            length > sizeof(payload) ||
            !read_exact(payload, length)) _exit(1);
        if (type == TETRACHEILOSTOMA_PROCESS_LINK_STATUS) {
            if (length != 1 || payload[0] > 1) _exit(1);
            atomic_store_explicit(&link_connected, payload[0] != 0, memory_order_relaxed);
            if (payload[0] == 0) {
                if (pthread_mutex_lock(&link_mutex) != 0) _exit(1);
                link_head = link_count = 0;
                pthread_mutex_unlock(&link_mutex);
            }
            continue;
        }
        if (type == TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE) {
            if (length > TETRACHEILOSTOMA_LINK_MAX_PAYLOAD ||
                pthread_mutex_lock(&link_mutex) != 0) _exit(1);
            if (link_count == TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY) _exit(1);
            size_t index = (link_head + link_count) % TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY;
            memcpy(link_queue[index], payload, length);
            link_lengths[index] = length;
            ++link_count;
            pthread_mutex_unlock(&link_mutex);
            continue;
        }
        rate = type == TETRACHEILOSTOMA_PROCESS_CONTROL ? tetracheilostoma_process_get_u32(payload) :
               length == 8 ? tetracheilostoma_process_get_u32(payload + 4) : TETRACHEILOSTOMA_CLOCK_ONE;
        if (rate < TETRACHEILOSTOMA_CLOCK_MIN) _exit(1);
        if (type == TETRACHEILOSTOMA_PROCESS_CONTROL) {
            buttons = tetracheilostoma_process_get_u32(payload + 4);
            if ((buttons & ~THUMBULATOR_BUTTON_ALL) != 0) _exit(1);
            atomic_store_explicit(&context->buttons, buttons, memory_order_relaxed);
            tetracheilostoma_worker_clock_heartbeat(rate);
            continue;
        }
        buttons = tetracheilostoma_process_get_u32(payload);
        if ((buttons & ~THUMBULATOR_BUTTON_ALL) != 0) _exit(1);
        if (pthread_mutex_lock(&control_mutex) != 0) _exit(1);
        if (resume_pending) _exit(1);
        tetracheilostoma_worker_clock_resume_at_rate(rate);
        atomic_store_explicit(&context->buttons, buttons, memory_order_relaxed);
        tetracheilostoma_worker_clock_heartbeat(rate);
        resume_pending = true;
        pthread_cond_signal(&control_ready);
        pthread_mutex_unlock(&control_mutex);
    }
}

static bool parent_connected(void *context)
{
    (void)context;
    static _Thread_local unsigned poll_count;
    struct pollfd fd = { protocol_fd, 0, 0 };
    int result;
    if (++poll_count < 256) return true;
    poll_count = 0;
    result = poll(&fd, 1, 0);
    if (result < 0 && errno != EINTR) {
        perror("tetracheilostoma worker: poll protocol socket");
        _exit(1);
    }
    if (result > 0 && (fd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
        fputs("tetracheilostoma worker: frontend disconnected\n", stderr);
        _exit(1);
    }
    tetracheilostoma_worker_clock_checkpoint();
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

static bool send_message(tetracheilostoma_process_message type, const void *payload, uint32_t length)
{
    uint8_t header[TETRACHEILOSTOMA_PROCESS_HEADER_SIZE];
    bool success;
    if (!tetracheilostoma_process_header_write(header, type, length)) return false;
    if (pthread_mutex_lock(&protocol_mutex) != 0) return false;
    success = write_exact(header, sizeof(header)) && write_exact(payload, length);
    if (pthread_mutex_unlock(&protocol_mutex) != 0) return false;
    return success;
}

void __real_mp_thread_create(void *(*entry)(void *), void *arg, size_t *stack_size);
void __real_mp_thread_finish(void);

void __wrap_mp_thread_create(void *(*entry)(void *), void *arg, size_t *stack_size)
{
    uint8_t payload[4];
    __real_mp_thread_create(entry, arg, stack_size);
    uint32_t count = atomic_fetch_add_explicit(&thread_count, 1, memory_order_relaxed) + 1;
    tetracheilostoma_process_put_u32(payload, count);
    if (!send_message(TETRACHEILOSTOMA_PROCESS_THREAD_STATUS, payload, sizeof(payload)))
        _exit(1);
}

void __wrap_mp_thread_finish(void)
{
    uint8_t payload[4];
    uint32_t count = atomic_load_explicit(&thread_count, memory_order_relaxed);
    if (count != 0)
        count = atomic_fetch_sub_explicit(&thread_count, 1, memory_order_relaxed) - 1;
    tetracheilostoma_process_put_u32(payload, count);
    if (!send_message(TETRACHEILOSTOMA_PROCESS_THREAD_STATUS, payload, sizeof(payload)))
        _exit(1);
    __real_mp_thread_finish();
}

/* The control mutex is held until the worker has parked at a frame, so an
 * early RESUME cannot wake the clock before the wait has been established. */
static bool receive_resume_locked(void)
{
    while (!resume_pending) {
        if (pthread_cond_wait(&control_ready, &control_mutex) != 0) return false;
    }
    resume_pending = false;
    return true;
}

static bool receive_resume(void)
{
    bool success;
    if (pthread_mutex_lock(&control_mutex) != 0) return false;
    success = receive_resume_locked();
    pthread_mutex_unlock(&control_mutex);
    return success;
}

static bool present(void *context, const thumby_framebuffer *buffer)
{
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
    bool success;
    (void)context;
    memcpy(payload, buffer->pixels, THUMBY_FRAMEBUFFER_SIZE);
    memcpy(payload + THUMBY_FRAMEBUFFER_SIZE, buffer->shading, THUMBY_FRAMEBUFFER_SIZE);
    if (pthread_mutex_lock(&control_mutex) != 0) return false;
    success = send_message(TETRACHEILOSTOMA_PROCESS_FRAME, payload, sizeof(payload));
    if (success) {
        tetracheilostoma_worker_clock_wait();
        success = receive_resume_locked();
        if (!success) tetracheilostoma_worker_clock_resume();
    }
    pthread_mutex_unlock(&control_mutex);
    return success;
}

static bool brightness(void *context, uint8_t level)
{
    (void)context;
    return send_message(TETRACHEILOSTOMA_PROCESS_BRIGHTNESS, &level, 1);
}

static bool buttons(void *context, uint32_t *value)
{
    *value = atomic_load_explicit(&((worker_context *)context)->buttons, memory_order_relaxed);
    return true;
}

static bool send_link(void *context, const uint8_t *data, size_t length)
{
    (void)context;
    return length <= TETRACHEILOSTOMA_LINK_MAX_PAYLOAD &&
           atomic_load_explicit(&link_connected, memory_order_relaxed) &&
           send_message(TETRACHEILOSTOMA_PROCESS_LINK_SEND, data, (uint32_t)length);
}

static bool receive_link(void *context, uint8_t *data, size_t capacity, size_t *length)
{
    (void)context;
    bool available = false;
    if (length == NULL || capacity < TETRACHEILOSTOMA_LINK_MAX_PAYLOAD ||
        pthread_mutex_lock(&link_mutex) != 0) return false;
    if (link_count != 0) {
        size_t incoming = link_lengths[link_head];
        if (incoming <= capacity) {
            memcpy(data, link_queue[link_head], incoming);
            *length = incoming;
            link_head = (link_head + 1) % TETRACHEILOSTOMA_LINK_QUEUE_CAPACITY;
            --link_count;
            available = true;
        }
    }
    pthread_mutex_unlock(&link_mutex);
    return available;
}

static bool link_is_connected(void *context)
{
    (void)context;
    return atomic_load_explicit(&link_connected, memory_order_relaxed);
}

static _Thread_local uint32_t last_input_generation;

static bool sampled_buttons(void *context, uint32_t *value)
{
    last_input_generation = tetracheilostoma_worker_clock_generation();
    return buttons(context, value);
}

static void idle_until_control_or_timer(void *context, uint64_t timeout_ns)
{
    (void)context;
    last_input_generation = tetracheilostoma_worker_clock_idle(last_input_generation, timeout_ns);
}

static bool send_tone(bool stop, uint32_t frequency, uint32_t duration)
{
    uint8_t payload[9] = { 0 };
    payload[0] = stop;
    tetracheilostoma_process_put_u32(payload + 1, frequency);
    tetracheilostoma_process_put_u32(payload + 5, duration);
    return send_message(TETRACHEILOSTOMA_PROCESS_TONE, payload, sizeof(payload));
}

static bool flush_audio_samples(void)
{
    bool success = true;
    if (pthread_mutex_lock(&audio_mutex) != 0) return false;
    if (audio_sample_count != 0) {
        success = send_message(TETRACHEILOSTOMA_PROCESS_AUDIO, audio_samples,
                               (uint32_t)(audio_sample_count * 2));
        audio_sample_count = 0;
    }
    if (pthread_mutex_unlock(&audio_mutex) != 0) return false;
    return success;
}

static bool queue_pwm_sample(void *context, uint16_t duty)
{
    bool success = true;
    (void)context;
    if (pthread_mutex_lock(&audio_mutex) != 0) return false;
    audio_samples[audio_sample_count * 2] = (uint8_t)duty;
    audio_samples[audio_sample_count * 2 + 1] = (uint8_t)(duty >> 8);
    if (++audio_sample_count == TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES) {
        success = send_message(TETRACHEILOSTOMA_PROCESS_AUDIO, audio_samples,
                               sizeof(audio_samples));
        audio_sample_count = 0;
    }
    if (pthread_mutex_unlock(&audio_mutex) != 0) return false;
    return success;
}

static bool play_tone(void *context, uint32_t frequency, uint32_t duration)
{
    (void)context;
    return send_tone(false, frequency, duration);
}

static bool stop_tone(void *context)
{
    (void)context;
    return flush_audio_samples() && send_tone(true, 0, 0);
}

static bool send_poly_event(void *context, const tetracheilostoma_poly_event *event)
{
    uint8_t payload[TETRACHEILOSTOMA_POLY_EVENT_SIZE];
    (void)context;
    tetracheilostoma_process_put_u32(payload, (uint32_t)event->timestamp_ns);
    tetracheilostoma_process_put_u32(payload + 4, (uint32_t)(event->timestamp_ns >> 32));
    tetracheilostoma_process_put_u32(payload + 8, event->operation);
    tetracheilostoma_process_put_u32(payload + 12, event->channel);
    tetracheilostoma_process_put_u32(payload + 16, event->value);
    tetracheilostoma_process_put_u32(payload + 20, event->tick_hz);
    return send_message(TETRACHEILOSTOMA_PROCESS_POLY, payload, sizeof(payload));
}

int main(void)
{
    uint8_t header[TETRACHEILOSTOMA_PROCESS_HEADER_SIZE], result_bytes[4], *payload;
    tetracheilostoma_process_message type;
    tetracheilostoma_process_start start;
    tetracheilostoma_status result;
    tetracheilostoma_config config;
    tetracheilostoma_font font_mappings[2];
    uint8_t small_font[THUMBULATOR_SMALL_FONT_SIZE], large_font[THUMBULATOR_LARGE_FONT_SIZE];
    size_t font_mapping_count = 0;
    thumby_framebuffer framebuffer = { 0 };
    static worker_context context;
    uint32_t length;
    char game_directory[64] = { 0 };
    char import_path[512] = { 0 };
    int stage_error;
    int input;
    protocol_fd = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
    if (protocol_fd < 0) {
        perror("tetracheilostoma worker: duplicate protocol socket");
        return 1;
    }
    input = open("/dev/null", O_RDONLY);
    if (input < 0) {
        perror("tetracheilostoma worker: open /dev/null");
        return 1;
    }
    if (dup2(input, STDIN_FILENO) < 0) {
        perror("tetracheilostoma worker: redirect stdin");
        close(input);
        return 1;
    }
    close(input);
    if (!read_exact(header, sizeof(header)) ||
        !tetracheilostoma_process_header_read(header, &type, &length) || type != TETRACHEILOSTOMA_PROCESS_START)
        return 1;
    payload = malloc(length);
    if (payload == NULL) return 1;
    if (!read_exact(payload, length)) {
        free(payload);
        return 1;
    }
    if (!tetracheilostoma_process_start_read(payload, length, &start)) {
        fputs("tetracheilostoma worker: invalid or incompatible startup payload\n", stderr);
        free(payload);
        return 1;
    }
    atomic_store_explicit(&link_connected, start.link_connected, memory_order_relaxed);
    {
        pthread_t control_thread;
        int error = pthread_create(&control_thread, NULL, control_loop, &context);
        if (error != 0) {
            fprintf(stderr, "tetracheilostoma worker: could not start control thread: %s\n", strerror(error));
            free(payload);
            return 1;
        }
        pthread_detach(control_thread);
    }
    if (!receive_resume()) {
        free(payload);
        return 1;
    }
    if (start.filesystem_root == NULL) {
        stage_error = tetracheilostoma_worker_files_stage(&start, game_directory, sizeof(game_directory));
        if (stage_error != 0) {
            fprintf(stderr, "tetracheilostoma worker: could not stage game files: %s\n", strerror(stage_error));
            result = TETRACHEILOSTOMA_EXCEPTION;
            goto send_result;
        }
    }
    if (start.file_count != 0) {
        tetracheilostoma_process_file file;
        if (!tetracheilostoma_process_start_file(&start, 0, &file)) {
            tetracheilostoma_worker_files_remove(&start, game_directory);
            result = TETRACHEILOSTOMA_EXCEPTION;
            goto send_result;
        }
        {
            const char *slash = strrchr(file.name, '/');
            if (slash != NULL) {
                size_t directory_length = (size_t)(slash - file.name);
                if (directory_length + 2 > sizeof(import_path)) {
                    tetracheilostoma_worker_files_remove(&start, game_directory);
                    result = TETRACHEILOSTOMA_EXCEPTION;
                    goto send_result;
                }
                import_path[0] = '/';
                memcpy(import_path + 1, file.name, directory_length);
                import_path[directory_length + 1] = '\0';
            }
        }
    }
    for (size_t i = 0; i < start.file_count; ++i) {
        tetracheilostoma_process_file file;
        if (!tetracheilostoma_process_start_file(&start, i, &file)) {
            tetracheilostoma_worker_files_remove(&start, game_directory);
            result = TETRACHEILOSTOMA_EXCEPTION;
            goto send_result;
        }
        if (strcmp(file.name, "lib/font3x5.bin") == 0 || strcmp(file.name, "lib/font8x8.bin") == 0) {
            const char *path = strcmp(file.name, "lib/font3x5.bin") == 0 ?
                               "/lib/font3x5.bin" : "/lib/font8x8.bin";
            font_mappings[font_mapping_count++] = (tetracheilostoma_font){
                .path = path, .data = file.data, .length = file.length
            };
            if (font_mapping_count == sizeof(font_mappings) / sizeof(font_mappings[0])) break;
        }
    }
    /* A pre-staged filesystem replaces the inline file table in the start message. */
    if (start.filesystem_root != NULL) {
        char path[512];
        int length = snprintf(path, sizeof(path), "%s/lib/font3x5.bin", start.filesystem_root);
        if (length > 0 && (size_t)length < sizeof(path) && thumbulator_libretro_read_small_font(path, small_font) == 0)
            font_mappings[font_mapping_count++] = (tetracheilostoma_font){ "/lib/font3x5.bin", small_font, sizeof(small_font) };
        length = snprintf(path, sizeof(path), "%s/lib/font8x8.bin", start.filesystem_root);
        if (length > 0 && (size_t)length < sizeof(path) && thumbulator_libretro_read_large_font(path, large_font) == 0)
            font_mappings[font_mapping_count++] = (tetracheilostoma_font){ "/lib/font8x8.bin", large_font, sizeof(large_font) };
    }
    const char *runtime_root = start.filesystem_root != NULL ? start.filesystem_root :
                               game_directory[0] == '\0' ? NULL : game_directory;
    const char *runtime_import = start.filesystem_import_path != NULL ? start.filesystem_import_path :
                                 import_path[0] == '\0' ? NULL : import_path;
    bool polysynth = tetracheilostoma_polysynth_supported(runtime_root, runtime_import);
    config = (tetracheilostoma_config){ .framebuffer = &framebuffer, .present = present, .buttons = sampled_buttons,
                                         .brightness = brightness,
                                         .idle = idle_until_control_or_timer,
                                         .context = &context, .poll = parent_connected, .default_font = start.font,
                                         .default_font_length = start.font_length,
                                         .fonts = font_mappings, .font_count = font_mapping_count,
                                         .play_tone = play_tone,
                                         .stop_tone = stop_tone,
                                         .pwm_sample = queue_pwm_sample,
                                         .hide_emulator_module = !start.expose_emulator_module,
                                         .empty_font_fallback = start.empty_font_fallback,
                                         .random_seed = start.random_seed,
                                         .link_send = send_link,
                                         .link_receive = receive_link,
                                         .link_connected = link_is_connected,
                                         .polysynth_compat = polysynth, .poly_event = send_poly_event,
                                         .ssd1306grey_compat = tetracheilostoma_ssd1306grey_supported(runtime_root, runtime_import),
                                         .dualplane_compat = tetracheilostoma_dualplane_supported(runtime_root, runtime_import),
                                         .filesystem_root = runtime_root,
                                         .filesystem_import_path = runtime_import };
    result = tetracheilostoma_run_source(&config, start.name, start.source, start.source_length);
    tetracheilostoma_worker_files_remove(&start, game_directory);
send_result:
#if defined(TETRACHEILOSTOMA_VM_PROFILE)
    thumbulator_vm_profile_dump();
#endif
    free(payload);
    tetracheilostoma_process_put_u32(result_bytes, (uint32_t)result);
    return send_message(TETRACHEILOSTOMA_PROCESS_FINISH, result_bytes, sizeof(result_bytes)) ? 0 : 1;
}
