// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "options.h"
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif
#include <string.h>

void thumbulator_libretro_options_register(retro_environment_t environment)
{
    static struct retro_core_option_v2_definition definitions[] = {
        {
            .key = "thumbulator_palette",
            .desc = "Palette",
            .info = "Select the display colors.",
            .values = { { "Default", NULL }, { "Light Mode", NULL }, { "Terminal", NULL },
                        { "Virtual", NULL }, { "Blue Raspberry", NULL },
                        { "Low Contrast", NULL }, { NULL, NULL } },
            .default_value = "Default"
        },
        {
            .key = "thumbulator_audio_filter_cutoff",
            .desc = "Audio Low-Pass Cutoff",
            .info = "Blend in two low-pass stages at this per-stage cutoff. Off leaves audio unchanged.",
            .values = { { "Off", NULL }, { "2 kHz", NULL }, { "4 kHz", NULL }, { "6 kHz", NULL },
                        { "8 kHz", NULL }, { "10 kHz", NULL }, { "12 kHz", NULL },
                        { "16 kHz", NULL }, { NULL, NULL } },
            .default_value = "Off"
        },
        {
            .key = "thumbulator_audio_filter_mix",
            .desc = "Audio Filter Mix",
            .info = "Blend filtered audio with original audio when the cutoff is enabled.",
            .values = { { "25%", NULL }, { "50%", NULL }, { "75%", NULL },
                        { "100%", NULL }, { NULL, NULL } },
            .default_value = "50%"
        },
#ifndef THUMBULATOR_LIBRETRO_HARDWARE
        {
            .key = "tetracheilostoma_mask_emulator",
            .desc = "Mask Emulator Module",
            .info = "Hide the emulator module from games. Changes apply when content starts or resets.",
            .values = { { "Enabled", NULL }, { "Disabled", NULL }, { NULL, NULL } },
            .default_value = "Enabled"
        },
        {
            .key = "tetracheilostoma_empty_font_fallback",
            .desc = "Empty Custom Font Fallback",
            .info = "Use the canonical font when a custom font file is empty and its dimensions match.",
            .values = { { "Enabled", NULL }, { "Disabled", NULL }, { NULL, NULL } },
            .default_value = "Enabled"
        },
#endif
#ifdef THUMBULATOR_LIBRETRO_HARDWARE
        {
            .key = "thumbulator_use_parent",
            .desc = "Use Python content directory",
            .info = "Use the content's parent directory for companion files.",
            .values = { { "Disabled", NULL }, { "Enabled", NULL }, { NULL, NULL } },
            .default_value = "Disabled"
        },
        {
            .key = "thumbulator_audio_model",
            .desc = "Audio Model",
            .info = "Reload content after changing. HLE refreshes PWM settings every 64 samples.",
            .values = { { "LLE", NULL }, { "HLE", NULL }, { NULL, NULL } },
            .default_value = "LLE"
        },
#ifndef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        {
            .key = "thumbulator_execution_backend",
            .desc = "CPU Backend",
            .info = "JIT translates eligible straight-line one-cycle instructions. Other instructions use the interpreter.",
            .values = { { "JIT", NULL }, { "Interpreter", NULL }, { NULL, NULL } },
            .default_value = "JIT"
        },
#endif
#endif
        { 0 }
    };
    static struct retro_core_options_v2 options = { NULL, definitions };
    static struct retro_variable legacy[] = {
        { "thumbulator_palette", "Palette; Default|Light Mode|Terminal|Virtual|Blue Raspberry|Low Contrast" },
        { "thumbulator_audio_filter_cutoff", "Audio Low-Pass Cutoff; Off|2 kHz|4 kHz|6 kHz|8 kHz|10 kHz|12 kHz|16 kHz" },
        { "thumbulator_audio_filter_mix", "Audio Filter Mix; 25%|50%|75%|100%" },
#ifndef THUMBULATOR_LIBRETRO_HARDWARE
        { "tetracheilostoma_mask_emulator", "Mask Emulator Module (restart); Enabled|Disabled" },
        { "tetracheilostoma_empty_font_fallback", "Empty Custom Font Fallback (restart); Enabled|Disabled" },
#endif
#ifdef THUMBULATOR_LIBRETRO_HARDWARE
        { "thumbulator_use_parent", "Use Python content directory; Disabled|Enabled" },
        { "thumbulator_audio_model", "Audio Model; LLE|HLE" },
#ifndef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        { "thumbulator_execution_backend", "CPU Backend; JIT|Interpreter" },
#endif
#endif
        { NULL, NULL }
    };
    unsigned version = 0;
    if (environment == NULL) return;
    if (environment(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2)
        environment(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &options);
    else
        environment(RETRO_ENVIRONMENT_SET_VARIABLES, legacy);
}

bool thumbulator_libretro_options_read(retro_environment_t environment, thumbulator_palette *palette)
{
    struct retro_variable variable = { "thumbulator_palette", NULL };
    if (environment == NULL || palette == NULL) return false;
    if (!environment(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) || variable.value == NULL) return true;
    if (strcmp(variable.value, "Default") == 0) *palette = THUMBULATOR_PALETTE_DEFAULT;
    else if (strcmp(variable.value, "Light Mode") == 0) *palette = THUMBULATOR_PALETTE_LIGHT;
    else if (strcmp(variable.value, "Terminal") == 0) *palette = THUMBULATOR_PALETTE_TERMINAL;
    else if (strcmp(variable.value, "Virtual") == 0) *palette = THUMBULATOR_PALETTE_VIRTUAL;
    else if (strcmp(variable.value, "Blue Raspberry") == 0) *palette = THUMBULATOR_PALETTE_BLUE_RASPBERRY;
    else if (strcmp(variable.value, "Low Contrast") == 0) *palette = THUMBULATOR_PALETTE_LOW_CONTRAST;
    else return false;
    return true;
}

bool thumbulator_libretro_audio_model_read(retro_environment_t environment,
                                           thumbulator_audio_model *model)
{
    struct retro_variable variable = { "thumbulator_audio_model", NULL };
    if (environment == NULL || model == NULL) return false;
    if (!environment(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) || variable.value == NULL)
        return true;
    if (strcmp(variable.value, "LLE") == 0) *model = THUMBULATOR_AUDIO_MODEL_LLE;
    else if (strcmp(variable.value, "HLE") == 0) *model = THUMBULATOR_AUDIO_MODEL_HLE;
    else return false;
    return true;
}

bool thumbulator_libretro_execution_backend_read(retro_environment_t environment,
                                                 thumbulator_execution_backend *backend)
{
    struct retro_variable variable = { "thumbulator_execution_backend", NULL };
    if (environment == NULL || backend == NULL) return false;
    if (!environment(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) || variable.value == NULL)
        return true;
    if (strcmp(variable.value, "Interpreter") == 0)
        *backend = THUMBULATOR_EXECUTION_INTERPRETER;
    else if (strcmp(variable.value, "JIT") == 0 ||
             strcmp(variable.value, "JIT (experimental)") == 0)
        *backend = THUMBULATOR_EXECUTION_JIT;
    else return false;
    return true;
}

bool thumbulator_libretro_audio_filter_read(retro_environment_t environment,
                                            thumbulator_audio_filter_settings *settings)
{
    struct retro_variable cutoff = { "thumbulator_audio_filter_cutoff", NULL };
    struct retro_variable mix = { "thumbulator_audio_filter_mix", NULL };
    thumbulator_audio_filter_settings updated;
    if (environment == NULL || settings == NULL) return false;
    updated = *settings;
    if (environment(RETRO_ENVIRONMENT_GET_VARIABLE, &cutoff) && cutoff.value != NULL) {
        if (strcmp(cutoff.value, "Off") == 0) updated.cutoff_hz = 0;
        else if (strcmp(cutoff.value, "2 kHz") == 0) updated.cutoff_hz = 2000;
        else if (strcmp(cutoff.value, "4 kHz") == 0) updated.cutoff_hz = 4000;
        else if (strcmp(cutoff.value, "6 kHz") == 0) updated.cutoff_hz = 6000;
        else if (strcmp(cutoff.value, "8 kHz") == 0) updated.cutoff_hz = 8000;
        else if (strcmp(cutoff.value, "10 kHz") == 0) updated.cutoff_hz = 10000;
        else if (strcmp(cutoff.value, "12 kHz") == 0) updated.cutoff_hz = 12000;
        else if (strcmp(cutoff.value, "16 kHz") == 0) updated.cutoff_hz = 16000;
        else return false;
    }
    if (environment(RETRO_ENVIRONMENT_GET_VARIABLE, &mix) && mix.value != NULL) {
        if (strcmp(mix.value, "25%") == 0) updated.mix_percent = 25;
        else if (strcmp(mix.value, "50%") == 0) updated.mix_percent = 50;
        else if (strcmp(mix.value, "75%") == 0) updated.mix_percent = 75;
        else if (strcmp(mix.value, "100%") == 0) updated.mix_percent = 100;
        else return false;
    }
    *settings = updated;
    return true;
}

void thumbulator_libretro_palette_colors(thumbulator_palette palette, uint32_t *background, uint32_t *foreground)
{
    *background = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00ffffff :
                  palette == THUMBULATOR_PALETTE_LOW_CONTRAST ? 0x00303030 : 0x00000000;
    *foreground = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00000000 :
                  palette == THUMBULATOR_PALETTE_LOW_CONTRAST ? 0x00cfcfcf :
                  palette == THUMBULATOR_PALETTE_TERMINAL ? 0x0000ff00 :
                  palette == THUMBULATOR_PALETTE_VIRTUAL ? 0x00ff0000 :
                  palette == THUMBULATOR_PALETTE_BLUE_RASPBERRY ? 0x000000ff : 0x00ffffff;
}

uint32_t thumbulator_libretro_palette_shade(thumbulator_palette palette, uint8_t intensity)
{
    uint32_t background, foreground, color = 0;
    unsigned shift;
    thumbulator_libretro_palette_colors(palette, &background, &foreground);
    for (shift = 0; shift < 24; shift += 8) {
        uint32_t dark = (background >> shift) & 255u;
        uint32_t light = (foreground >> shift) & 255u;
        color |= ((dark * (255u - intensity) + light * intensity + 127u) / 255u) << shift;
    }
    return color;
}

uint32_t thumbulator_libretro_palette_lut(thumbulator_palette palette, uint8_t intensity)
{
    static uint32_t lut[6][256];
    static bool lut_ready[6];
    unsigned index = palette <= THUMBULATOR_PALETTE_LOW_CONTRAST ?
                     (unsigned)palette : THUMBULATOR_PALETTE_DEFAULT;
    if (!lut_ready[index]) {
        unsigned value;
        for (value = 0; value < 256; ++value)
            lut[index][value] = thumbulator_libretro_palette_shade(palette, (uint8_t)value);
        lut_ready[index] = true;
    }
    return lut[index][intensity];
}

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
static uint32x4_t scale_rgb_neon(uint32x4_t color, uint32_t brightness)
{
    uint32x4_t red = vandq_u32(vshrq_n_u32(color, 16), vdupq_n_u32(255));
    uint32x4_t green = vandq_u32(vshrq_n_u32(color, 8), vdupq_n_u32(255));
    uint32x4_t blue = vandq_u32(color, vdupq_n_u32(255));
    uint64x2_t red_lo = vmull_u32(vget_low_u32(vmulq_n_u32(red, brightness)), vdup_n_u32(33027));
    uint64x2_t red_hi = vmull_u32(vget_high_u32(vmulq_n_u32(red, brightness)), vdup_n_u32(33027));
    uint64x2_t green_lo = vmull_u32(vget_low_u32(vmulq_n_u32(green, brightness)), vdup_n_u32(33027));
    uint64x2_t green_hi = vmull_u32(vget_high_u32(vmulq_n_u32(green, brightness)), vdup_n_u32(33027));
    uint64x2_t blue_lo = vmull_u32(vget_low_u32(vmulq_n_u32(blue, brightness)), vdup_n_u32(33027));
    uint64x2_t blue_hi = vmull_u32(vget_high_u32(vmulq_n_u32(blue, brightness)), vdup_n_u32(33027));
    red = vcombine_u32(vshrn_n_u64(red_lo, 22), vshrn_n_u64(red_hi, 22));
    green = vcombine_u32(vshrn_n_u64(green_lo, 22), vshrn_n_u64(green_hi, 22));
    blue = vcombine_u32(vshrn_n_u64(blue_lo, 22), vshrn_n_u64(blue_hi, 22));
    return vorrq_u32(vorrq_u32(vshlq_n_u32(red, 16), vshlq_n_u32(green, 8)), blue);
}
#endif

void thumbulator_libretro_palette_convert(thumbulator_palette palette, const uint32_t *pixels,
                                          uint32_t *output, size_t count, unsigned brightness)
{
    size_t i = 0;
    if (pixels == NULL || output == NULL) return;
    if (brightness > 127) brightness = 127;
    if (brightness == 127) {
        for (; i < count; ++i)
            output[i] = thumbulator_libretro_palette_lut(palette, (uint8_t)pixels[i]);
        return;
    }
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if (brightness != 127) {
        for (; i + 4 <= count; i += 4) {
            uint32_t colors[4];
            unsigned lane;
            for (lane = 0; lane < 4; ++lane)
                colors[lane] = thumbulator_libretro_palette_lut(palette, (uint8_t)pixels[i + lane]);
            vst1q_u32(output + i, scale_rgb_neon(vld1q_u32(colors), brightness));
        }
    }
#endif
    for (; i < count; ++i) {
        uint32_t color = thumbulator_libretro_palette_lut(palette, (uint8_t)pixels[i]);
        output[i] = (((color >> 16) * brightness / 127u) << 16) |
                    ((((color >> 8) & 255u) * brightness / 127u) << 8) |
                    ((color & 255u) * brightness / 127u);
    }
}
