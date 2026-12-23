// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio.h"
#include "module.h"

static const thumbulator_native_config *active_config;

static mp_obj_t audio_play(mp_obj_t frequency, mp_obj_t duration)
{
    mp_int_t hz = mp_obj_get_int(frequency);
    mp_int_t milliseconds = mp_obj_get_int(duration);
    if (hz <= 0 || milliseconds < 0 ||
        (uint64_t)hz > UINT32_MAX || (uint64_t)milliseconds > UINT32_MAX)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid tone"));
    if (active_config->play_tone == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("audio output unavailable"));
    if (!active_config->play_tone(active_config->context, (uint32_t)hz, (uint32_t)milliseconds))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("audio output failed"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(audio_play_obj, audio_play);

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

void thumbulator_native_audio_register(const thumbulator_native_config *config)
{
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t module = mp_obj_new_module(qstr_from_str("thumbyAudio"));
    mp_obj_t audio = mp_obj_new_module(qstr_from_str("_thumbulator_audio"));
    active_config = config;
    thumbulator_native_add_attribute(audio, "play", MP_OBJ_FROM_PTR(&audio_play_obj));
    thumbulator_native_add_attribute(audio, "stop", MP_OBJ_FROM_PTR(&audio_stop_obj));
    thumbulator_native_add_attribute(thumby, "audio", audio);
    thumbulator_native_add_attribute(module, "audio", audio);
}

void thumbulator_native_audio_detach(void)
{
    active_config = NULL;
}
