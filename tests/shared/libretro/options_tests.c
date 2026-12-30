// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "options.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static const char *backend_option = "JIT";
static const char *palette_option = "Default";
static bool saw_jit_option;

static bool RETRO_CALLCONV option_environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION) {
        *(unsigned *)data = 2;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2) {
        const struct retro_core_option_v2_definition *definition =
            ((const struct retro_core_options_v2 *)data)->definitions;
        for (; definition != NULL && definition->key != NULL; ++definition) {
            if (strcmp(definition->key, "thumbulator_execution_backend") == 0) {
                saw_jit_option = strcmp(definition->default_value, "JIT") == 0 &&
                                 strcmp(definition->values[0].value,
                                        "JIT") == 0 &&
                                 strcmp(definition->values[1].value, "Interpreter") == 0;
            }
        }
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_execution_backend") == 0) {
            variable->value = backend_option;
            return true;
        }
        if (strcmp(variable->key, "thumbulator_palette") == 0) {
            variable->value = palette_option;
            return true;
        }
    }
    return false;
}

int main(void)
{
    unsigned intensity;
    thumbulator_execution_backend backend = THUMBULATOR_EXECUTION_INTERPRETER;
    thumbulator_palette palette = THUMBULATOR_PALETTE_DEFAULT;
    thumbulator_libretro_options_register(option_environment);
    CHECK(saw_jit_option);
    CHECK(thumbulator_libretro_execution_backend_read(option_environment, &backend));
    CHECK(backend == THUMBULATOR_EXECUTION_JIT);
    palette_option = "Low Contrast";
    CHECK(thumbulator_libretro_options_read(option_environment, &palette));
    CHECK(palette == THUMBULATOR_PALETTE_LOW_CONTRAST);
    backend_option = "Interpreter";
    CHECK(thumbulator_libretro_execution_backend_read(option_environment, &backend));
    CHECK(backend == THUMBULATOR_EXECUTION_INTERPRETER);
    backend_option = "JIT";
    CHECK(thumbulator_libretro_execution_backend_read(option_environment, &backend));
    CHECK(backend == THUMBULATOR_EXECUTION_JIT);
    backend_option = "JIT (experimental)";
    CHECK(thumbulator_libretro_execution_backend_read(option_environment, &backend));
    CHECK(backend == THUMBULATOR_EXECUTION_JIT);
    backend_option = "unknown";
    CHECK(!thumbulator_libretro_execution_backend_read(option_environment, &backend));
    CHECK(backend == THUMBULATOR_EXECUTION_JIT);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, 0) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, 255) == 0x00ffffff);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, 0) == 0x00ffffff);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, 255) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, 0) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, 255) == 0x0000ff00);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, 255) == 0x00ff0000);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, 255) == 0x000000ff);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LOW_CONTRAST, 0) == 0x00303030);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LOW_CONTRAST, 255) == 0x00cfcfcf);
    for (intensity = 0; intensity < 256; ++intensity) {
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, intensity) ==
              intensity * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, intensity) ==
              (255u - intensity) * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, intensity) ==
              (intensity << 8));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, intensity) ==
              (intensity << 16));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity) ==
              intensity);
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LOW_CONTRAST, intensity) ==
              (48u + (159u * intensity + 127u) / 255u) * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_DEFAULT, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_LIGHT, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_TERMINAL, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_VIRTUAL, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_LOW_CONTRAST, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LOW_CONTRAST, intensity));
    }
    {
        uint32_t pixels[256], output[256];
        int palette_value;
        unsigned brightness;
        for (intensity = 0; intensity < 256; ++intensity) pixels[intensity] = intensity;
        for (palette_value = THUMBULATOR_PALETTE_DEFAULT;
             palette_value <= THUMBULATOR_PALETTE_LOW_CONTRAST; ++palette_value) {
            for (brightness = 0; brightness <= 127; ++brightness) {
                thumbulator_palette selected = (thumbulator_palette)palette_value;
                thumbulator_libretro_palette_convert(selected, pixels, output, 256, brightness);
                for (intensity = 0; intensity < 256; ++intensity) {
                    uint32_t color = thumbulator_libretro_palette_lut(selected, (uint8_t)intensity);
                    uint32_t expected = (((color >> 16) * brightness / 127u) << 16) |
                                        ((((color >> 8) & 255u) * brightness / 127u) << 8) |
                                        ((color & 255u) * brightness / 127u);
                    CHECK(output[intensity] == expected);
                }
            }
        }
    }
    return 0;
}
