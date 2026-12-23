// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "session.h"
#include "font_assets.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { SESSION_TONE_CAPACITY = 256 };

struct thumbulator_native_session {
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    atomic_bool stop;
    atomic_bool system_error;
    atomic_bool worker_done;
    thumbulator_session_state state;
    thumbulator_native_status result;
    uint32_t buttons;
    thumby_framebuffer framebuffer;
    thumby_framebuffer frame;
    char *name;
    char *source;
    size_t length;
    uint8_t *font;
    size_t font_length;
    thumbulator_native_font *fonts;
    size_t font_count;
    thumbulator_session_tone tones[SESSION_TONE_CAPACITY];
    size_t tone_head;
    size_t tone_count;
};

static void session_error(thumbulator_native_session *session)
{
    atomic_store_explicit(&session->system_error, true, memory_order_release);
}

static bool session_poll(void *context)
{
    thumbulator_native_session *session = context;
    return !atomic_load_explicit(&session->stop, memory_order_acquire) &&
           !atomic_load_explicit(&session->system_error, memory_order_acquire);
}

static bool session_buttons(void *context, uint32_t *buttons)
{
    thumbulator_native_session *session = context;
    if (pthread_mutex_lock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    *buttons = session->buttons;
    if (pthread_mutex_unlock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    return true;
}

static bool session_queue_tone(thumbulator_native_session *session, thumbulator_session_tone tone)
{
    bool success = true;
    if (pthread_mutex_lock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    if (session->tone_count == SESSION_TONE_CAPACITY) {
        success = false;
    } else {
        size_t index = (session->tone_head + session->tone_count) % SESSION_TONE_CAPACITY;
        session->tones[index] = tone;
        ++session->tone_count;
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    return success;
}

static bool session_play_tone(void *context, uint32_t frequency_hz, uint32_t duration_ms)
{
    return session_queue_tone(context, (thumbulator_session_tone){ false, frequency_hz, duration_ms });
}

static bool session_stop_tone(void *context)
{
    return session_queue_tone(context, (thumbulator_session_tone){ true, 0, 0 });
}

static bool session_present(void *context, const thumby_framebuffer *buffer)
{
    thumbulator_native_session *session = context;
    bool success = true;
    if (pthread_mutex_lock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    session->frame = *buffer;
    session->state = THUMBULATOR_SESSION_FRAME;
    while (success && session->state != THUMBULATOR_SESSION_RUNNING &&
           !atomic_load_explicit(&session->stop, memory_order_acquire)) {
        if (pthread_cond_wait(&session->changed, &session->mutex) != 0) success = false;
    }
    if (!success) session_error(session);
    if (pthread_mutex_unlock(&session->mutex) != 0) {
        session_error(session);
        return false;
    }
    return success;
}

static void *session_worker(void *context)
{
    thumbulator_native_session *session = context;
    thumbulator_native_config config = { .framebuffer = &session->framebuffer, .present = session_present,
                                         .buttons = session_buttons, .context = session, .poll = session_poll,
                                         .default_font = session->font, .default_font_length = session->font_length,
                                         .fonts = session->fonts, .font_count = session->font_count,
                                         .play_tone = session_play_tone, .stop_tone = session_stop_tone };
    bool success = true;
    thumbulator_native_status result = THUMBULATOR_NATIVE_INTERRUPTED;
    if (pthread_mutex_lock(&session->mutex) != 0) {
        session_error(session);
        atomic_store_explicit(&session->worker_done, true, memory_order_release);
        return NULL;
    }
    while (session->state == THUMBULATOR_SESSION_READY &&
           !atomic_load_explicit(&session->stop, memory_order_acquire)) {
        if (pthread_cond_wait(&session->changed, &session->mutex) != 0) {
            success = false;
            session_error(session);
            break;
        }
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) {
        session_error(session);
        atomic_store_explicit(&session->worker_done, true, memory_order_release);
        return NULL;
    }
    if (success && !atomic_load_explicit(&session->stop, memory_order_acquire)) {
        result = thumbulator_native_run_source(&config, session->name, session->source, session->length);
        if (result == THUMBULATOR_NATIVE_OK &&
            atomic_load_explicit(&session->stop, memory_order_acquire))
            result = THUMBULATOR_NATIVE_INTERRUPTED;
    }
    if (pthread_mutex_lock(&session->mutex) != 0) {
        session_error(session);
        atomic_store_explicit(&session->worker_done, true, memory_order_release);
        return NULL;
    }
    session->result = result;
    session->state = THUMBULATOR_SESSION_FINISHED;
    if (pthread_mutex_unlock(&session->mutex) != 0) session_error(session);
    atomic_store_explicit(&session->worker_done, true, memory_order_release);
    return NULL;
}

thumbulator_session_status thumbulator_session_create_with_fonts(const char *name, const char *source, size_t length,
                                                                 const uint8_t *font, size_t font_length,
                                                                 const thumbulator_native_font *fonts,
                                                                 size_t font_count, thumbulator_native_session **out)
{
    thumbulator_native_session *session;
    size_t name_length, fonts_size;
    if (out == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    *out = NULL;
    if (name == NULL || name[0] == '\0' || source == NULL ||
        memchr(source, '\0', length) != NULL ||
        (font == NULL ? font_length != 0 : font_length == 0 || font_length % 5 != 0) ||
        !thumbulator_native_fonts_size(fonts, font_count, &fonts_size))
        return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    name_length = strlen(name);
    if (name_length == SIZE_MAX) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    session = calloc(1, sizeof(*session));
    if (session == NULL) return THUMBULATOR_SESSION_OUT_OF_MEMORY;
    session->name = malloc(name_length + 1);
    session->source = malloc(length == 0 ? 1 : length);
    session->font = font == NULL ? NULL : malloc(font_length);
    session->fonts = fonts_size == 0 ? NULL : malloc(fonts_size);
    if (session->name == NULL || session->source == NULL || (font != NULL && session->font == NULL) ||
        (fonts_size != 0 && session->fonts == NULL)) {
        free(session->name);
        free(session->source);
        free(session->font);
        free(session->fonts);
        free(session);
        return THUMBULATOR_SESSION_OUT_OF_MEMORY;
    }
    memcpy(session->name, name, name_length + 1);
    memcpy(session->source, source, length);
    session->length = length;
    if (font != NULL) memcpy(session->font, font, font_length);
    session->font_length = font_length;
    if (font_count != 0) thumbulator_native_fonts_copy(session->fonts, fonts, font_count);
    session->font_count = font_count;
    session->state = THUMBULATOR_SESSION_READY;
    atomic_init(&session->stop, false);
    atomic_init(&session->system_error, false);
    atomic_init(&session->worker_done, false);
    if (pthread_mutex_init(&session->mutex, NULL) != 0) {
        free(session->name);
        free(session->source);
        free(session->font);
        free(session->fonts);
        free(session);
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    }
    if (pthread_cond_init(&session->changed, NULL) != 0) {
        pthread_mutex_destroy(&session->mutex);
        free(session->name);
        free(session->source);
        free(session->font);
        free(session->fonts);
        free(session);
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    }
    if (pthread_create(&session->thread, NULL, session_worker, session) != 0) {
        pthread_cond_destroy(&session->changed);
        pthread_mutex_destroy(&session->mutex);
        free(session->name);
        free(session->source);
        free(session->font);
        free(session->fonts);
        free(session);
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    }
    *out = session;
    return THUMBULATOR_SESSION_OK;
}

thumbulator_session_status thumbulator_session_create_with_font(const char *name, const char *source, size_t length,
                                                                const uint8_t *font, size_t font_length,
                                                                thumbulator_native_session **out)
{
    return thumbulator_session_create_with_fonts(name, source, length, font, font_length, NULL, 0, out);
}

thumbulator_session_status thumbulator_session_create(const char *name, const char *source, size_t length,
                                                      thumbulator_native_session **out)
{
    return thumbulator_session_create_with_font(name, source, length, NULL, 0, out);
}

thumbulator_session_status thumbulator_session_state_get(thumbulator_native_session *session,
                                                         thumbulator_session_state *state,
                                                         thumbulator_native_status *result)
{
    if (session == NULL || state == NULL || result == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (atomic_load_explicit(&session->system_error, memory_order_acquire))
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    *state = session->state;
    *result = session->result;
    if (pthread_mutex_unlock(&session->mutex) != 0 ||
        atomic_load_explicit(&session->system_error, memory_order_acquire))
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    return THUMBULATOR_SESSION_OK;
}

thumbulator_session_status thumbulator_session_resume(thumbulator_native_session *session, uint32_t buttons)
{
    thumbulator_session_status result = THUMBULATOR_SESSION_OK;
    if (session == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0)
        return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (atomic_load_explicit(&session->system_error, memory_order_acquire))
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (session->state != THUMBULATOR_SESSION_READY || atomic_load(&session->stop)) {
        result = THUMBULATOR_SESSION_WRONG_STATE;
    } else {
        session->buttons = buttons;
        session->state = THUMBULATOR_SESSION_RUNNING;
        if (pthread_cond_signal(&session->changed) != 0) {
            session_error(session);
            result = THUMBULATOR_SESSION_SYSTEM_ERROR;
        }
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    return result;
}

thumbulator_session_status thumbulator_session_take_frame(thumbulator_native_session *session,
                                                          thumby_framebuffer *frame)
{
    thumbulator_session_status result = THUMBULATOR_SESSION_OK;
    if (session == NULL || frame == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (atomic_load_explicit(&session->system_error, memory_order_acquire))
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (session->state != THUMBULATOR_SESSION_FRAME || atomic_load(&session->stop)) {
        result = THUMBULATOR_SESSION_WRONG_STATE;
    } else {
        *frame = session->frame;
        session->state = THUMBULATOR_SESSION_READY;
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    return result;
}

thumbulator_session_status thumbulator_session_take_tone(thumbulator_native_session *session,
                                                         thumbulator_session_tone *tone, bool *available)
{
    if (session == NULL || tone == NULL || available == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (atomic_load_explicit(&session->system_error, memory_order_acquire))
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    *available = session->tone_count != 0;
    if (*available) {
        *tone = session->tones[session->tone_head];
        session->tone_head = (session->tone_head + 1) % SESSION_TONE_CAPACITY;
        --session->tone_count;
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    return THUMBULATOR_SESSION_OK;
}

thumbulator_session_status thumbulator_session_stop(thumbulator_native_session *session)
{
    if (session == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    atomic_store_explicit(&session->stop, true, memory_order_release);
    if (pthread_cond_broadcast(&session->changed) != 0) {
        session_error(session);
        pthread_mutex_unlock(&session->mutex);
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    }
    if (pthread_mutex_unlock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    return THUMBULATOR_SESSION_OK;
}

thumbulator_session_status thumbulator_session_destroy(thumbulator_native_session *session)
{
    if (session == NULL) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    if (!atomic_load_explicit(&session->worker_done, memory_order_acquire)) {
        if (pthread_mutex_lock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
        if (session->state != THUMBULATOR_SESSION_FINISHED) {
            pthread_mutex_unlock(&session->mutex);
            return THUMBULATOR_SESSION_WRONG_STATE;
        }
        if (pthread_mutex_unlock(&session->mutex) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    }
    if (pthread_join(session->thread, NULL) != 0) return THUMBULATOR_SESSION_SYSTEM_ERROR;
    if (pthread_cond_destroy(&session->changed) != 0 || pthread_mutex_destroy(&session->mutex) != 0)
        return THUMBULATOR_SESSION_SYSTEM_ERROR;
    free(session->name);
    free(session->source);
    free(session->font);
    free(session->fonts);
    free(session);
    return THUMBULATOR_SESSION_OK;
}
