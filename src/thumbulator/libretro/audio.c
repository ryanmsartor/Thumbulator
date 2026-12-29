// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio.h"

#include <string.h>

enum { AUDIO_RATE = 48000, BUZZER_PIN = 28, BUZZER_SLICE = 6 };
enum {
    HLE_CONFIGURED = 1u,
    HLE_OUTPUT_ENABLED = 2u,
    HLE_INVERT = 4u
};

static bool refresh_audio_configuration(thumbulator_firmware_audio *audio,
                                        const rp2040 *chip)
{
    const rp2040_pwm_slice *slice = &chip->peripherals.pwm[BUZZER_SLICE];
    uint32_t ctrl = chip->peripherals.gpio_ctrl[BUZZER_PIN];
    uint32_t output_override = (ctrl >> 8) & 3u;
    uint32_t enable_override = (ctrl >> 12) & 3u;
    uint32_t period = slice->active_top + 1u;
    bool channel_b = (slice->control & 64u) != 0;
    uint32_t compare = channel_b ?
                       (slice->active_compare >> 16) :
                       (slice->active_compare & 0xffffu);
    bool configured = (chip->peripherals.reset_control & RP2040_RESET_PWM) == 0 &&
                      (slice->control & 1u) != 0 &&
                      (slice->divider >> 4) != 0 &&
                      slice->counter_known;
    audio->hle_flags = 0;
    if (!configured) {
        return false;
    }
    if (!audio->cache_valid ||
        audio->clock_revision != chip->clock_revision ||
        audio->period != period ||
        audio->compare != compare ||
        audio->pwm_control != slice->control ||
        audio->pwm_divider != slice->divider ||
        audio->gpio_ctrl != ctrl) {
        uint64_t system_clock_hz = rp2040_clock_frequency_hz(chip, RP2040_CLOCK_SYS);
        uint64_t numerator = system_clock_hz * UINT64_C(16) * UINT64_C(65536);
        uint64_t denominator = (uint64_t)AUDIO_RATE * slice->divider * period;
        audio->increment = denominator != 0 ? numerator / denominator : 0;
        audio->clock_revision = chip->clock_revision;
        audio->period = period;
        audio->compare = compare;
        audio->pwm_control = slice->control;
        audio->pwm_divider = slice->divider;
        audio->gpio_ctrl = ctrl;
        audio->cache_valid = true;
    }
    audio->hle_threshold =
        (uint32_t)(((uint64_t)compare << 16) / period);
    audio->hle_flags = HLE_CONFIGURED;
    if (
            (ctrl & 0x1fu) == 4 && output_override < 2 && enable_override != 2 &&
            (chip->peripherals.reset_control &
             (RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0)) == 0 &&
            (chip->peripherals.pads_bank0[BUZZER_PIN + 1] & 0x80u) == 0 &&
            compare != 0 && compare < period)
        audio->hle_flags |= HLE_OUTPUT_ENABLED;
    if (((channel_b ? (slice->control >> 3) : (slice->control >> 2)) & 1u) != 0 ||
        output_override == 1)
        audio->hle_flags |= HLE_INVERT;
    return true;
}

int16_t thumbulator_firmware_audio_sample(thumbulator_firmware_audio *audio, const rp2040 *chip)
{
    bool high;
    int16_t sample = 0;
    if (!refresh_audio_configuration(audio, chip)) return 0;
    high = ((uint64_t)audio->phase * audio->period >> 16) < audio->compare;
    if ((audio->hle_flags & HLE_OUTPUT_ENABLED) != 0) {
        if ((audio->hle_flags & HLE_INVERT) != 0) high = !high;
        sample = high ? 8192 : -8192;
    }
    audio->phase = (uint32_t)((uint64_t)audio->phase + audio->increment);
    audio->phase &= UINT32_C(0xffff);
    return sample;
}

void thumbulator_firmware_audio_fill_hle(thumbulator_firmware_audio *audio, const rp2040 *chip,
                                         int16_t *samples, size_t frames)
{
    size_t i;
    if (audio == NULL || chip == NULL || samples == NULL || frames == 0) return;
    if (!refresh_audio_configuration(audio, chip)) {
        memset(samples, 0, frames * 2 * sizeof(*samples));
        return;
    }
    if ((audio->hle_flags & HLE_OUTPUT_ENABLED) == 0) {
        audio->phase = (uint32_t)((uint64_t)audio->phase +
                                  audio->increment * (uint64_t)frames);
        audio->phase &= UINT32_C(0xffff);
        memset(samples, 0, frames * 2 * sizeof(*samples));
        return;
    }
    for (i = 0; i < frames; ++i) {
        bool high = audio->phase < audio->hle_threshold;
        int16_t sample = 0;
        if ((audio->hle_flags & HLE_INVERT) != 0) high = !high;
        sample = high ? 8192 : -8192;
        samples[2 * i] = sample;
        samples[2 * i + 1] = sample;
        audio->phase = (uint32_t)((uint64_t)audio->phase + audio->increment);
        audio->phase &= UINT32_C(0xffff);
    }
}
