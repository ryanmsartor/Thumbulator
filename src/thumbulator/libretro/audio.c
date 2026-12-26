// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio.h"

enum { AUDIO_RATE = 48000, BUZZER_PIN = 28, BUZZER_SLICE = 6 };

void thumbulator_firmware_audio_begin_frame(thumbulator_firmware_audio *audio)
{
    if (audio != NULL) {
        audio->hle_frame_valid = false;
        audio->hle_sample_index = 0;
    }
}

int16_t thumbulator_firmware_audio_sample(thumbulator_firmware_audio *audio, const rp2040 *chip,
                                          thumbulator_audio_model model)
{
    if (model == THUMBULATOR_AUDIO_MODEL_HLE && audio->hle_frame_valid &&
        (audio->hle_sample_index & 63u) != 0) {
        bool high;
        ++audio->hle_sample_index;
        if (!audio->hle_configured) return 0;
        high = ((uint64_t)audio->phase * audio->period >> 16) < audio->compare;
        if (audio->hle_invert) high = !high;
        audio->phase = (uint32_t)((uint64_t)audio->phase + audio->increment);
        return audio->hle_output_enabled ? (high ? 8192 : -8192) : 0;
    }
    const rp2040_pwm_slice *slice = &chip->peripherals.pwm[BUZZER_SLICE];
    uint32_t ctrl = chip->peripherals.gpio_ctrl[BUZZER_PIN];
    uint32_t output_override = (ctrl >> 8) & 3u;
    uint32_t enable_override = (ctrl >> 12) & 3u;
    uint32_t period = slice->active_top + 1u;
    bool channel_b = (slice->control & 64u) != 0;
    uint32_t compare = channel_b ?
                       (slice->active_compare >> 16) :
                       (slice->active_compare & 0xffffu);
    bool high;
    int16_t sample = 0;
    bool configured = (chip->peripherals.reset_control & RP2040_RESET_PWM) == 0 &&
                      (slice->control & 1u) != 0 &&
                      (slice->divider >> 4) != 0 &&
                      slice->counter_known;
    bool output_enabled;
    if (!configured) {
        if (model == THUMBULATOR_AUDIO_MODEL_HLE) {
            audio->hle_frame_valid = true;
            audio->hle_configured = false;
        }
        if (model == THUMBULATOR_AUDIO_MODEL_HLE) ++audio->hle_sample_index;
        return 0;
    }
    if (!audio->cache_valid ||
        audio->period != period ||
        audio->compare != compare ||
        audio->pwm_control != slice->control ||
        audio->pwm_divider != slice->divider ||
        audio->gpio_ctrl != ctrl) {
        uint64_t system_clock_hz = rp2040_clock_frequency_hz(chip, RP2040_CLOCK_SYS);
        uint64_t numerator = system_clock_hz * UINT64_C(16) * UINT64_C(65536);
        uint64_t denominator = (uint64_t)AUDIO_RATE * slice->divider * period;
        audio->increment = denominator != 0 ? numerator / denominator : 0;
        audio->period = period;
        audio->compare = compare;
        audio->pwm_control = slice->control;
        audio->pwm_divider = slice->divider;
        audio->gpio_ctrl = ctrl;
        audio->cache_valid = true;
    }
    output_enabled =
            (ctrl & 0x1fu) == 4 && output_override < 2 && enable_override != 2 &&
            (chip->peripherals.reset_control &
             (RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0)) == 0 &&
            (chip->peripherals.pads_bank0[BUZZER_PIN + 1] & 0x80u) == 0 &&
            compare != 0 && compare < period;
    if (model == THUMBULATOR_AUDIO_MODEL_HLE) {
        audio->hle_frame_valid = true;
        audio->hle_configured = true;
        audio->hle_output_enabled = output_enabled;
        audio->hle_invert =
            ((channel_b ? (slice->control >> 3) : (slice->control >> 2)) & 1u) != 0 ||
            output_override == 1;
    }
    high = ((uint64_t)audio->phase * period >> 16) < compare;
    if (output_enabled) {
        uint32_t invert = channel_b ? (slice->control >> 3) : (slice->control >> 2);
        if ((invert & 1u) != 0) high = !high;
        if (output_override == 1) high = !high;
        sample = high ? 8192 : -8192;
    }
    if (model == THUMBULATOR_AUDIO_MODEL_HLE) ++audio->hle_sample_index;
    audio->phase = (uint32_t)((uint64_t)audio->phase + audio->increment);
    audio->phase &= UINT32_C(0xffff);
    return sample;
}
