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
            .values = { { "Default", NULL }, { "Light Mode", NULL }, { "Terminal", NULL }, { NULL, NULL } },
            .default_value = "Default"
        },
        { 0 }
    };
    static struct retro_core_options_v2 options = { NULL, definitions };
    static struct retro_variable legacy[] = {
        { "thumbulator_palette", "Palette; Default|Light Mode|Terminal" },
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
    else return false;
    return true;
}

void thumbulator_libretro_palette_colors(thumbulator_palette palette, uint32_t *background, uint32_t *foreground)
{
    *background = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00ffffff : 0x00000000;
    *foreground = palette == THUMBULATOR_PALETTE_LIGHT ? 0x00000000 :
                  palette == THUMBULATOR_PALETTE_TERMINAL ? 0x0080ff80 : 0x00ffffff;
}
