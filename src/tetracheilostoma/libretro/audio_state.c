// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_state.h"
#include "process_protocol.h"

#include <string.h>

enum { TONE_SIZE = 24, TONES_OFFSET = 8, COUNT_OFFSET = 56, SAMPLES_OFFSET = 60 };

static void put_u64(uint8_t *data, uint64_t value)
{
    tetracheilostoma_process_put_u32(data, (uint32_t)value);
    tetracheilostoma_process_put_u32(data + 4, (uint32_t)(value >> 32));
}

static uint64_t get_u64(const uint8_t *data)
{
    return tetracheilostoma_process_get_u32(data) | (uint64_t)tetracheilostoma_process_get_u32(data + 4) << 32;
}

static bool valid_tone(const thumby_tone *tone)
{
    uint64_t maximum;
    if (tone->sample_rate == 0 || tone->phase >= tone->sample_rate ||
        (tone->remaining != 0 && tone->frequency == 0))
        return false;
    maximum = (uint64_t)UINT32_MAX * tone->sample_rate;
    return tone->remaining <= maximum / 1000 + (maximum % 1000 != 0);
}

static void write_tone(uint8_t *data, const thumby_tone *tone)
{
    tetracheilostoma_process_put_u32(data, tone->sample_rate);
    tetracheilostoma_process_put_u32(data + 4, tone->frequency);
    put_u64(data + 8, tone->phase);
    put_u64(data + 16, tone->remaining);
}

static thumby_tone read_tone(const uint8_t *data)
{
    return (thumby_tone){ tetracheilostoma_process_get_u32(data), tetracheilostoma_process_get_u32(data + 4),
                          get_u64(data + 8), get_u64(data + 16) };
}

bool tetracheilostoma_libretro_audio_state_save(const thumby_tone *tone, const thumbulator_libretro_audio *audio,
                                          uint8_t *data, size_t size)
{
    size_t i;
    if (tone == NULL || audio == NULL || data == NULL || size < THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE ||
        !valid_tone(tone) || !valid_tone(&audio->mixer.tone) ||
        tone->sample_rate != audio->mixer.tone.sample_rate ||
        audio->offset > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY ||
        audio->count > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY - audio->offset)
        return false;
    memset(data, 0, THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE);
    memcpy(data, "TAS1", 4);
    tetracheilostoma_process_put_u32(data + 4, 1);
    write_tone(data + TONES_OFFSET, tone);
    write_tone(data + TONES_OFFSET + TONE_SIZE, &audio->mixer.tone);
    tetracheilostoma_process_put_u32(data + COUNT_OFFSET, (uint32_t)audio->count);
    for (i = 0; i < audio->count * 2; ++i) {
        uint16_t sample = (uint16_t)audio->samples[audio->offset * 2 + i];
        data[SAMPLES_OFFSET + i * 2] = (uint8_t)sample;
        data[SAMPLES_OFFSET + i * 2 + 1] = (uint8_t)(sample >> 8);
    }
    return true;
}

bool tetracheilostoma_libretro_audio_state_load(thumby_tone *tone, thumbulator_libretro_audio *audio,
                                          const uint8_t *data, size_t size)
{
    thumby_tone saved_tone, saved_mixer;
    thumbulator_libretro_audio restored = { 0 };
    uint32_t count;
    size_t i;
    if (tone == NULL || audio == NULL || data == NULL || size < THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE ||
        memcmp(data, "TAS1", 4) != 0 || tetracheilostoma_process_get_u32(data + 4) != 1)
        return false;
    saved_tone = read_tone(data + TONES_OFFSET);
    saved_mixer = read_tone(data + TONES_OFFSET + TONE_SIZE);
    count = tetracheilostoma_process_get_u32(data + COUNT_OFFSET);
    if (!valid_tone(&saved_tone) || !valid_tone(&saved_mixer) ||
        saved_tone.sample_rate != saved_mixer.sample_rate ||
        tone->sample_rate != saved_tone.sample_rate ||
        audio->mixer.tone.sample_rate != saved_mixer.sample_rate ||
        count > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY)
        return false;
    restored.mixer.tone = saved_mixer;
    restored.count = count;
    for (i = 0; i < (size_t)count * 2; ++i) {
        uint16_t sample = (uint16_t)data[SAMPLES_OFFSET + i * 2] |
                          (uint16_t)data[SAMPLES_OFFSET + i * 2 + 1] << 8;
        restored.samples[i] = (int16_t)(sample < 0x8000 ? (int32_t)sample : (int32_t)sample - 0x10000);
    }
    *tone = saved_tone;
    *audio = restored;
    return true;
}
