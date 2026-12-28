// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_OPTIONS_H
#define THUMBULATOR_LIBRETRO_OPTIONS_H

#include "libretro.h"
#include <stdint.h>

typedef enum {
    THUMBULATOR_PALETTE_DEFAULT,
    THUMBULATOR_PALETTE_LIGHT,
    THUMBULATOR_PALETTE_TERMINAL,
    THUMBULATOR_PALETTE_VIRTUAL,
    THUMBULATOR_PALETTE_BLUE_RASPBERRY,
    THUMBULATOR_PALETTE_LOW_CONTRAST
} thumbulator_palette;

typedef enum {
    THUMBULATOR_AUDIO_MODEL_LLE,
    THUMBULATOR_AUDIO_MODEL_HLE
} thumbulator_audio_model;

typedef enum {
    THUMBULATOR_EXECUTION_INTERPRETER,
    THUMBULATOR_EXECUTION_JIT
} thumbulator_execution_backend;

typedef struct {
    uint32_t cutoff_hz;
    unsigned mix_percent;
} thumbulator_audio_filter_settings;

void thumbulator_libretro_options_register(retro_environment_t environment);
/* An unavailable value leaves the palette unchanged; an unknown value returns false. */
bool thumbulator_libretro_options_read(retro_environment_t environment, thumbulator_palette *palette);
/* An unavailable value leaves the model unchanged; an unknown value returns false. */
bool thumbulator_libretro_audio_model_read(retro_environment_t environment,
                                           thumbulator_audio_model *model);
bool thumbulator_libretro_execution_backend_read(retro_environment_t environment,
                                                 thumbulator_execution_backend *backend);
/* Missing option values leave the supplied settings unchanged. */
bool thumbulator_libretro_audio_filter_read(retro_environment_t environment,
                                            thumbulator_audio_filter_settings *settings);
void thumbulator_libretro_palette_colors(thumbulator_palette palette, uint32_t *background, uint32_t *foreground);
uint32_t thumbulator_libretro_palette_shade(thumbulator_palette palette, uint8_t intensity);
uint32_t thumbulator_libretro_palette_lut(thumbulator_palette palette, uint8_t intensity);
void thumbulator_libretro_palette_convert(thumbulator_palette palette, const uint32_t *pixels,
                                          uint32_t *output, size_t count, unsigned brightness);

#endif
