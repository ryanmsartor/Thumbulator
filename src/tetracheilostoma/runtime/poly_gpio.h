// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_POLY_GPIO_H
#define TETRACHEILOSTOMA_POLY_GPIO_H
#include "poly_protocol.h"
#include <stdbool.h>
#include <stdint.h>

enum { TETRACHEILOSTOMA_GPIO_COUNT = 30, TETRACHEILOSTOMA_GPIO_FIFO = 4 };
typedef struct {
    uint32_t hz, count, pending[TETRACHEILOSTOMA_GPIO_FIFO], noise;
    uint64_t phase, fractional;
    unsigned read, used;
    bool configured, noise_mode, high;
} tetracheilostoma_gpio_voice;
typedef struct {
    tetracheilostoma_gpio_voice voices[TETRACHEILOSTOMA_POLY_CHANNELS];
    int8_t pins[TETRACHEILOSTOMA_GPIO_COUNT];
    uint64_t timestamp_ns;
    unsigned enabled;
    bool anchored;
} tetracheilostoma_poly_gpio;

void tetracheilostoma_poly_gpio_init(tetracheilostoma_poly_gpio *model);
bool tetracheilostoma_poly_gpio_bind(tetracheilostoma_poly_gpio *model, unsigned channel, unsigned pin);
void tetracheilostoma_poly_gpio_event(tetracheilostoma_poly_gpio *model, const tetracheilostoma_poly_event *event);
bool tetracheilostoma_poly_gpio_sample(tetracheilostoma_poly_gpio *model, unsigned pin, uint64_t time_ns);
#endif
