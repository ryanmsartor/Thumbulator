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
#ifdef THUMBULATOR_LIBRETRO_HARDWARE
        {
            .key = "thumbulator_approximate_boot",
            .desc = "Experimental boot inputs",
            .info = "Use approximate hardware inputs for the pinned firmware.",
            .values = { { "Disabled", NULL }, { "Enabled", NULL }, { NULL, NULL } },
            .default_value = "Disabled"
        },
        {
            .key = "thumbulator_use_parent",
            .desc = "Use Python content directory",
            .info = "Use the content's parent directory for companion files.",
            .values = { { "Disabled", NULL }, { "Enabled", NULL }, { NULL, NULL } },
            .default_value = "Disabled"
        },
#endif
        { 0 }
    };
    static struct retro_core_options_v2 options = { NULL, definitions };
    static struct retro_variable legacy[] = {
        { "thumbulator_palette", "Palette; Default|Light Mode|Terminal|Virtual|Blue Raspberry" },
#ifdef THUMBULATOR_LIBRETRO_HARDWARE
        { "thumbulator_approximate_boot", "Experimental boot inputs; Disabled|Enabled" },
        { "thumbulator_use_parent", "Use Python content directory; Disabled|Enabled" },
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
