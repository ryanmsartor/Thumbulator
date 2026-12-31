// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "poly_gpio.h"
#include <stdint.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static void event(tetracheilostoma_poly_gpio *m, uint64_t ns, uint32_t op, uint32_t channel, uint32_t value, uint32_t hz)
{
    tetracheilostoma_poly_event e = { ns, op, channel, value, hz };
    tetracheilostoma_poly_gpio_event(m, &e);
}
static uint32_t step(uint32_t x) { return (x >> 1) | (((x ^ (x >> 21)) & 1u) << 21); }
int main(void)
{
    tetracheilostoma_poly_gpio m, split;
    const uint64_t base = UINT64_C(1000000000), ms = UINT64_C(1000000);
    tetracheilostoma_poly_gpio_init(&m);
    event(&m, base, TETRACHEILOSTOMA_POLY_RESET, 0, 0, 0);
    event(&m, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 1000);
    event(&m, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 9, 0);
    event(&m, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0);
    CHECK(tetracheilostoma_poly_gpio_bind(&m, 0, 7));
    CHECK(!tetracheilostoma_poly_gpio_bind(&m, 7, 7));
    event(&m, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 1, 0, 1000);
    event(&m, base, TETRACHEILOSTOMA_POLY_WRITE, 1, 9, 0);
    CHECK(tetracheilostoma_poly_gpio_bind(&m, 1, 8));
    CHECK(!tetracheilostoma_poly_gpio_sample(&m, 7, base + 9 * ms));
    CHECK(tetracheilostoma_poly_gpio_sample(&m, 7, base + 10 * ms));
    CHECK(tetracheilostoma_poly_gpio_sample(&m, 8, base + 10 * ms));
    CHECK(!tetracheilostoma_poly_gpio_sample(&m, 9, base + 10 * ms));
    event(&m, base + 11 * ms, TETRACHEILOSTOMA_POLY_WRITE, 0, 19, 0);
    CHECK(!tetracheilostoma_poly_gpio_sample(&m, 7, base + 20 * ms));
    CHECK(tetracheilostoma_poly_gpio_sample(&m, 7, base + 40 * ms));
    event(&m, base + 41 * ms, TETRACHEILOSTOMA_POLY_MIXER, 0, 0, 0);
    CHECK(tetracheilostoma_poly_gpio_sample(&m, 7, base + 5000 * ms));
    event(&m, base + 5000 * ms, TETRACHEILOSTOMA_POLY_WRITE, 0, 0, 0);
    CHECK(!tetracheilostoma_poly_gpio_sample(&m, 7, base + 5001 * ms));

    tetracheilostoma_poly_gpio_init(&m);
    event(&m, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 1, 1000);
    event(&m, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 1, 0);
    event(&m, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0);
    CHECK(tetracheilostoma_poly_gpio_bind(&m, 0, 21));
    split = m;
    (void)tetracheilostoma_poly_gpio_sample(&m, 21, base + 1000 * ms);
    uint32_t expected = 1;
    for (unsigned i = 0; i < 500; ++i) expected = step(expected);
    CHECK(m.voices[0].noise == expected);
    (void)tetracheilostoma_poly_gpio_sample(&split, 21, base + 500 * ms);
    (void)tetracheilostoma_poly_gpio_sample(&split, 21, base + 1000 * ms);
    CHECK(split.voices[0].noise == m.voices[0].noise && split.voices[0].phase == m.voices[0].phase);
    /* Large jumps remain bounded and agree with two smaller jumps. */
    (void)tetracheilostoma_poly_gpio_sample(&m, 21, base + UINT64_C(10000000000000));
    (void)tetracheilostoma_poly_gpio_sample(&split, 21, base + UINT64_C(5000000000000));
    (void)tetracheilostoma_poly_gpio_sample(&split, 21, base + UINT64_C(10000000000000));
    CHECK(split.voices[0].noise == m.voices[0].noise);
    return 0;
}
