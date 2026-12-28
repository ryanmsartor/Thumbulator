// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "options.h"
#include <string.h>

void thumbulator_libretro_options_register(retro_environment_t environment)
{
    static struct retro_core_option_v2_definition definitions[] = {
        {
            .key = "thumbulator_palette",
            .desc = "Palette",
            .info = "Select the display colors.",
            .values = { { "Default", NULL }, { "Light Mode", NULL }, { "Terminal", NULL },
                        { "Virtual", NULL }, { "Blue Raspberry", NULL }, { NULL, NULL } },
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
            .info = "JIT executes supported Thumb instruction blocks natively. Unsupported instructions use the interpreter.",
            .values = { { "JIT (experimental)", NULL }, { "Interpreter", NULL }, { NULL, NULL } },
            .default_value = "JIT (experimental)"
        },
#endif
#endif
        { 0 }
    };
    static struct retro_core_options_v2 options = { NULL, definitions };
    static struct retro_variable legacy[] = {
        { "thumbulator_palette", "Palette; Default|Light Mode|Terminal|Virtual|Blue Raspberry" },
        { "thumbulator_audio_filter_cutoff", "Audio Low-Pass Cutoff; Off|2 kHz|4 kHz|6 kHz|8 kHz|10 kHz|12 kHz|16 kHz" },
        { "thumbulator_audio_filter_mix", "Audio Filter Mix; 25%|50%|75%|100%" },
#ifdef THUMBULATOR_LIBRETRO_HARDWARE
        { "thumbulator_use_parent", "Use Python content directory; Disabled|Enabled" },
        { "thumbulator_audio_model", "Audio Model; LLE|HLE" },
#ifndef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        { "thumbulator_execution_backend", "CPU Backend; JIT (experimental)|Interpreter" },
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
    else if (strcmp(variable.value, "JIT (experimental)") == 0)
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
    *background = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00ffffff : 0x00000000;
    *foreground = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00000000 :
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
    static uint32_t lut[5][256];
    static bool lut_ready[5];
    unsigned index = palette <= THUMBULATOR_PALETTE_BLUE_RASPBERRY ?
                     (unsigned)palette : THUMBULATOR_PALETTE_DEFAULT;
    if (!lut_ready[index]) {
        unsigned value;
        for (value = 0; value < 256; ++value)
            lut[index][value] = thumbulator_libretro_palette_shade(palette, (uint8_t)value);
        lut_ready[index] = true;
    }
    return lut[index][intensity];
}
