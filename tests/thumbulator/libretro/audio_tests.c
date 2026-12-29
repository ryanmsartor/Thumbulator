// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static rp2040 chip;

int main(void)
{
    thumbulator_firmware_audio audio = { 0 };
    int16_t hle_samples[128];
    rp2040_pwm_slice *slice = &chip.peripherals.pwm[6];
    int16_t previous = 0, sample;
    unsigned i, transitions = 0;
    chip.peripherals.clock_selected_configured[RP2040_CLOCK_SYS] = true;
    chip.peripherals.clock_selected[RP2040_CLOCK_SYS] = 2;
    chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] = 0x21;
    chip.peripherals.clock_div[RP2040_CLOCK_SYS] = 0x100;
    chip.peripherals.pll[RP2040_PLL_USB].cs = 1;
    chip.peripherals.pll[RP2040_PLL_USB].fbdiv = 125;
    chip.peripherals.pll[RP2040_PLL_USB].prim = 0x62000;
    chip.peripherals.gpio_ctrl[28] = 4;
    slice->control = 1;
    slice->divider = 32;
    slice->top = 62499;
    slice->active_top = slice->top;
    slice->compare = 31250;
    slice->active_compare = slice->compare;
    slice->counter_known = true;
    audio.phase = 0;
    slice->control = 64 | 1;
    slice->compare = (31250u << 16) | 10000u;
    slice->active_compare = slice->compare;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 8192);
    CHECK(audio.cache_valid && audio.increment != 0 &&
          audio.period == slice->top + 1u);
    {
        uint64_t previous_increment = audio.increment;
        chip.peripherals.pll[RP2040_PLL_USB].fbdiv = 120;
        chip.peripherals.pll[RP2040_PLL_USB].prim = 0x65000;
        ++chip.clock_revision;
        (void)thumbulator_firmware_audio_sample(&audio, &chip);
        CHECK(audio.increment < previous_increment && audio.increment != 0);
        chip.peripherals.pll[RP2040_PLL_USB].fbdiv = 125;
        chip.peripherals.pll[RP2040_PLL_USB].prim = 0x62000;
        ++chip.clock_revision;
    }
    audio.phase = 0;
    slice->control |= 8;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == -8192);
    slice->control = 1;
    slice->compare = 31250u;
    slice->active_compare = slice->compare;
    for (i = 0; i < 4800; ++i) {
        sample = thumbulator_firmware_audio_sample(&audio, &chip);
        CHECK(sample == 8192 || sample == -8192);
        if (previous != 0 && sample != previous) ++transitions;
        previous = sample;
    }
    CHECK(transitions >= 198 && transitions <= 200);
    audio.phase = 0;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 8192);
    audio.phase = 0;
    slice->control |= 4;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == -8192);
    slice->control = 1;
    chip.peripherals.gpio_ctrl[28] = 4 | (1u << 8);
    audio.phase = 0;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == -8192);
    chip.peripherals.gpio_ctrl[28] = 4;
    slice->compare = 0;
    slice->active_compare = slice->compare;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    slice->compare = slice->top + 1;
    slice->active_compare = slice->compare;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    slice->compare = 31250;
    slice->active_compare = slice->compare;
    chip.peripherals.gpio_ctrl[28] = 5;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    chip.peripherals.gpio_ctrl[28] = 4 | (2u << 8);
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    chip.peripherals.gpio_ctrl[28] = 4 | (2u << 12);
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    chip.peripherals.gpio_ctrl[28] = 4;
    chip.peripherals.pads_bank0[29] = 0x80;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    chip.peripherals.pads_bank0[29] = 0;
    chip.peripherals.reset_control = RP2040_RESET_PWM;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    chip.peripherals.reset_control = 0;
    slice->control = 0;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    slice->control = 1;
    slice->divider = 0;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    slice->divider = 32;
    slice->counter_known = false;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 0);
    slice->counter_known = true;
    CHECK(thumbulator_firmware_audio_sample(&audio, &chip) == 8192);
    audio = (thumbulator_firmware_audio){ 0 };
    slice->control = 1;
    slice->divider = 32;
    slice->active_top = 62499;
    slice->active_compare = 31250;
    slice->counter_known = true;
    thumbulator_firmware_audio_fill_hle(&audio, &chip, hle_samples, 64);
    CHECK(hle_samples[0] == 8192 && hle_samples[1] == 8192);
    CHECK(audio.hle_threshold ==
          (uint32_t)((((uint64_t)slice->active_compare & 0xffffu) << 16) /
                     (slice->active_top + 1u)));
    slice->active_compare = 0;
    audio.phase = 1234;
    thumbulator_firmware_audio_fill_hle(&audio, &chip, hle_samples, 64);
    for (i = 0; i < 128; ++i) CHECK(hle_samples[i] == 0);
    CHECK(audio.phase ==
          ((uint32_t)(1234u + audio.increment * UINT64_C(64)) & UINT32_C(0xffff)));
    slice->control = 0;
    thumbulator_firmware_audio_fill_hle(&audio, &chip, hle_samples, 64);
    for (i = 0; i < 128; ++i) CHECK(hle_samples[i] == 0);
    slice->control = 1;
    thumbulator_firmware_audio_fill_hle(&audio, &chip, hle_samples, 64);
    for (i = 0; i < 128; ++i) CHECK(hle_samples[i] == 0);
    return 0;
}
