// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

typedef struct {
    unsigned frames;
    uint8_t last_pixel;
    bool succeed;
    uint32_t buttons;
    const uint32_t *button_sequence;
    size_t button_sequence_size;
    size_t button_sequence_index;
    const thumbulator_native_config *nested_config;
    thumbulator_native_status nested_status;
} present_state;

static bool present(void *context, const thumby_framebuffer *buffer)
{
    present_state *state = context;
    ++state->frames;
    state->last_pixel = buffer->pixels[THUMBY_FRAMEBUFFER_SIZE - 1];
    if (state->button_sequence_index < state->button_sequence_size)
        state->buttons = state->button_sequence[state->button_sequence_index++];
    if (state->nested_config != NULL)
        state->nested_status = thumbulator_native_run(state->nested_config, "raise Exception()");
    return state->succeed;
}

static bool buttons(void *context, uint32_t *mask)
{
    present_state *state = context;
    *mask = state->buttons;
    return state->succeed;
}

int main(void)
{
    thumby_framebuffer buffer;
    present_state state = { .succeed = true };
    thumbulator_native_config config = { &buffer, present, buttons, &state };
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(thumbulator_native_run(NULL, "") == THUMBULATOR_NATIVE_INVALID_ARGUMENT);
    CHECK(thumbulator_native_run(&config, NULL) == THUMBULATOR_NATIVE_INVALID_ARGUMENT);
    CHECK(thumbulator_native_run(&config, "assert sum(range(10)) == 45") == THUMBULATOR_NATIVE_OK);
    CHECK(thumbulator_native_run(&config, "raise ValueError('expected')") == THUMBULATOR_NATIVE_EXCEPTION);
    {
        static const char source[] = "x=1\nassert False";
        static const char nul_source[] = { 'x', '=', '1', '\0', 'x', '=', '2' };
        CHECK(thumbulator_native_run_source(&config, "game.py", source, 4) == THUMBULATOR_NATIVE_OK);
        CHECK(thumbulator_native_run_source(&config, "game.py", source, sizeof(source) - 1) ==
              THUMBULATOR_NATIVE_EXCEPTION);
        CHECK(thumbulator_native_run_source(&config, "game.py", nul_source, sizeof(nul_source)) ==
              THUMBULATOR_NATIVE_INVALID_ARGUMENT);
        CHECK(thumbulator_native_run_source(&config, "", source, sizeof(source)) ==
              THUMBULATOR_NATIVE_INVALID_ARGUMENT);
        CHECK(thumbulator_native_run_source(&config, "bad.py", "if", 2) ==
              THUMBULATOR_NATIVE_EXCEPTION);
    }
    state.nested_config = &config;
    CHECK(thumbulator_native_run(&config,
          "import thumby\n"
          "d = thumby.display\n"
          "assert d.width == 72 and d.height == 40\n"
          "d.fill(0)\n"
          "d.setPixel(71, 39, 1)\n"
          "d.setPixel(72, 0, 1)\n"
          "assert d.getPixel(71, 39) == 1 and d.getPixel(-1, 0) == 0\n"
          "d.update()\n"
    ) == THUMBULATOR_NATIVE_OK);
    CHECK(state.frames == 1 && state.last_pixel == 0x80);
    CHECK(state.nested_status == THUMBULATOR_NATIVE_BUSY);
    state.nested_config = NULL;
    state.buttons = THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_LEFT;
    CHECK(thumbulator_native_run(&config,
          "import thumby\n"
          "assert thumby.buttonA.pressed() and not thumby.buttonB.pressed()\n"
          "assert thumby.buttonL.pressed() and not thumby.buttonR.pressed()\n"
          "assert thumby.inputPressed() and thumby.actionPressed() and thumby.dpadPressed()\n"
    ) == THUMBULATOR_NATIVE_OK);
    state.buttons = 1u << 8;
    CHECK(thumbulator_native_run(&config, "import thumby\nthumby.buttonA.pressed()") ==
          THUMBULATOR_NATIVE_EXCEPTION);
    state.buttons = 0;
    CHECK(thumbulator_native_run(&config, "import thumby\nassert not thumby.inputPressed()") ==
          THUMBULATOR_NATIVE_OK);
    {
        static const uint32_t sequence[] = { THUMBULATOR_BUTTON_A, 0, THUMBULATOR_BUTTON_A, 0,
                                             THUMBULATOR_BUTTON_UP };
        state.button_sequence = sequence;
        state.button_sequence_size = sizeof(sequence) / sizeof(sequence[0]);
        CHECK(thumbulator_native_run(&config,
              "import thumby\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "assert thumby.actionJustPressed()\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "thumby.buttonA.update()\n"
              "thumby.display.update()\n"
              "thumby.buttonA.update()\n"
              "thumby.display.update()\n"
              "assert thumby.buttonA.justPressed()\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "assert thumby.dpadJustPressed()\n"
        ) == THUMBULATOR_NATIVE_OK);
        state.button_sequence = NULL;
        state.button_sequence_size = state.button_sequence_index = 0;
        state.buttons = 0;
    }
    state.buttons = THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_B;
    CHECK(thumbulator_native_run(&config,
          "import thumby\n"
          "assert thumby.inputJustPressed()\n"
          "assert thumby.actionJustPressed()\n"
          "assert not thumby.actionJustPressed()\n"
    ) == THUMBULATOR_NATIVE_OK);
    state.buttons = 0;
    config.buttons = NULL;
    CHECK(thumbulator_native_run(&config, "import thumby\nthumby.buttonA.pressed()") ==
          THUMBULATOR_NATIVE_EXCEPTION);
    config.buttons = buttons;
    state.succeed = false;
    CHECK(thumbulator_native_run(&config, "import thumby\nthumby.display.update()") ==
          THUMBULATOR_NATIVE_EXCEPTION);
    CHECK(state.frames == 7);
    config.present = NULL;
    CHECK(thumbulator_native_run(&config, "import thumby\nthumby.display.update()") ==
          THUMBULATOR_NATIVE_EXCEPTION);
    return 0;
}
