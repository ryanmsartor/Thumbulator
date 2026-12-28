// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "usermods/vm_hook/vm_hook.h"
#include "audio.h"
#include "module.h"

#include <errno.h>
#include <time.h>

static const tetracheilostoma_config *active_config;
static mp_obj_t audio_module;

static mp_obj_t audio_set_enabled(size_t count, const mp_obj_t *args)
{
    mp_int_t enabled = count ? mp_obj_get_int(args[0]) : 1;
    tetracheilostoma_add_attribute(audio_module, "enabled", MP_OBJ_NEW_SMALL_INT(enabled > 0));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(audio_set_enabled_obj, 0, 1, audio_set_enabled);

static mp_obj_t audio_play(mp_obj_t frequency, mp_obj_t duration)
{
    if (!mp_obj_is_true(mp_load_attr(audio_module, qstr_from_str("enabled")))) return mp_const_none;
    mp_int_t hz = mp_obj_get_int(frequency);
    mp_int_t milliseconds = mp_obj_get_int(duration);
    if (hz <= 0 || milliseconds < 0 ||
        (uint64_t)hz > UINT32_MAX || (uint64_t)milliseconds > UINT32_MAX)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid tone"));
    /* The board's 80 kHz carrier is ultrasonic; PWM duty carries the audio. */
    if (hz > 20000) {
        if (active_config->stop_tone == NULL)
            mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("audio output unavailable"));
        if (!active_config->stop_tone(active_config->context))
            mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("audio output failed"));
        return mp_const_none;
    }
    if (active_config->play_tone == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("audio output unavailable"));
    if (!active_config->play_tone(active_config->context, (uint32_t)hz, (uint32_t)milliseconds))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("audio output failed"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(audio_play_obj, audio_play);

static mp_obj_t audio_set(mp_obj_t frequency)
{
    return audio_play(frequency, mp_obj_new_int_from_uint(UINT32_MAX));
}
static MP_DEFINE_CONST_FUN_OBJ_1(audio_set_obj, audio_set);

static mp_obj_t audio_stop(size_t count, const mp_obj_t *args)
{
    (void)count;
    (void)args;
    if (active_config->stop_tone == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("audio output unavailable"));
    if (!active_config->stop_tone(active_config->context))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("audio output failed"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(audio_stop_obj, 0, 1, audio_stop);

static mp_obj_t audio_play_blocking(mp_obj_t frequency, mp_obj_t duration)
{
    struct timespec start, now;
    const struct timespec delay = { 0, 1000000 };
    uint64_t elapsed;
    mp_int_t milliseconds = mp_obj_get_int(duration);
    bool enabled = mp_obj_is_true(mp_load_attr(audio_module, qstr_from_str("enabled")));
    if (enabled && active_config->stop_tone == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("audio output unavailable"));
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) mp_raise_OSError(errno);
    audio_play(frequency, duration);
    if (milliseconds < 0) return enabled ? audio_stop(0, NULL) : mp_const_none;
    do {
        thumbulator_vm_poll();
        mp_handle_pending(true);
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) mp_raise_OSError(errno);
        elapsed = (uint64_t)(now.tv_sec - start.tv_sec) * 1000;
        if (now.tv_nsec >= start.tv_nsec) elapsed += (uint64_t)(now.tv_nsec - start.tv_nsec) / 1000000;
        else elapsed -= (uint64_t)(start.tv_nsec - now.tv_nsec + 999999) / 1000000;
        if (elapsed < (uint64_t)milliseconds &&
            nanosleep(&delay, NULL) != 0 && errno != EINTR) mp_raise_OSError(errno);
    } while (elapsed < (uint64_t)milliseconds);
    return enabled ? audio_stop(0, NULL) : mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(audio_play_blocking_obj, audio_play_blocking);

void tetracheilostoma_audio_register(const tetracheilostoma_config *config)
{
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t module = mp_obj_new_module(qstr_from_str("thumbyAudio"));
    mp_obj_t audio = mp_obj_new_module(qstr_from_str("_thumbulator_audio"));
    active_config = config;
    audio_module = audio;
    tetracheilostoma_add_attribute(audio, "enabled", MP_OBJ_NEW_SMALL_INT(1));
    tetracheilostoma_add_attribute(audio, "setEnabled", MP_OBJ_FROM_PTR(&audio_set_enabled_obj));
    tetracheilostoma_add_attribute(audio, "set", MP_OBJ_FROM_PTR(&audio_set_obj));
    tetracheilostoma_add_attribute(audio, "play", MP_OBJ_FROM_PTR(&audio_play_obj));
    tetracheilostoma_add_attribute(audio, "stop", MP_OBJ_FROM_PTR(&audio_stop_obj));
    tetracheilostoma_add_attribute(audio, "playBlocking", MP_OBJ_FROM_PTR(&audio_play_blocking_obj));
    tetracheilostoma_add_attribute(thumby, "audio", audio);
    tetracheilostoma_add_attribute(module, "audio", audio);
}

void tetracheilostoma_audio_detach(void)
{
    active_config = NULL;
}
