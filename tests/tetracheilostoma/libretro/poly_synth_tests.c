// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "poly_synth.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static bool event(tetracheilostoma_poly_synth *s, uint64_t ns, unsigned op, unsigned channel, unsigned value, unsigned hz)
{
    tetracheilostoma_poly_event e = { ns, op, channel, value, hz };
    return tetracheilostoma_poly_enqueue(s, &e);
}

int main(void)
{
    tetracheilostoma_poly_synth s;
    int16_t samples[160] = { 0 };
    const uint64_t base = UINT64_C(1000000000);
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_RESET, 0, 0, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 1, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 9, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 1, 19, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 2, 0));
    tetracheilostoma_poly_render(&s, samples, 40);
    CHECK(samples[0] == -8192 && samples[9 * 2] == -8192);
    CHECK(samples[10 * 2] == 0 && samples[19 * 2] == 0);
    CHECK(samples[20 * 2] == 0 && samples[30 * 2] == 8192);
    for (size_t i = 0; i < 40; ++i) CHECK(samples[i * 2] == samples[i * 2 + 1]);
    CHECK(event(&s, base + UINT64_C(50000000), TETRACHEILOSTOMA_POLY_MIXER, 0, 0, 0));
    memset(samples, 0, sizeof(samples));
    tetracheilostoma_poly_render(&s, samples, 20);
    CHECK(samples[0] != 0 && samples[10 * 2] == 0 && samples[19 * 2] == 0);
    /* Unmixed voices still run while the mixer is active, matching PIO's
     * shared inhibit pin; their samples do not enter the output. */
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 1, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 9, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 1, 9, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0));
    memset(samples, 0, sizeof(samples));
    tetracheilostoma_poly_render(&s, samples, 10);
    CHECK(samples[0] == -8192 && s.voices[0].high && s.voices[1].high);
    CHECK(!event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 8, 0));
    CHECK(!event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 7, 0, 1000));
    CHECK(!event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 50000001));
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 4, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 9, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0));
    memset(samples, 0, sizeof(samples));
    tetracheilostoma_poly_render(&s, samples, 20);
    CHECK(samples[4 * 2] == -8192 && samples[5 * 2] == 8192 &&
          samples[14 * 2] == 8192 && samples[15 * 2] == -8192);
    /* Existing audio is mixed, with saturating output. */
    for (size_t i = 0; i < 160; ++i) samples[i] = INT16_MIN;
    tetracheilostoma_poly_render(&s, samples, 10);
    CHECK(samples[0] == INT16_MIN);
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 0, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 9, 0));
    for (unsigned value = 19; value <= 59; value += 10)
        CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, value, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0));
    memset(samples, 0, sizeof(samples));
    tetracheilostoma_poly_render(&s, samples, 1);
    CHECK(s.voices[0].used == 4 && s.voices[0].pending[0] == 19 &&
          s.voices[0].pending[1] == 29 && s.voices[0].pending[2] == 39 &&
          s.voices[0].pending[3] == 59);
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    for (unsigned i = 0; i < TETRACHEILOSTOMA_POLY_QUEUE; ++i)
        CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 0, 0));
    CHECK(!event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 0, 0));
    tetracheilostoma_poly_render(&s, samples, 1);
    CHECK(s.count == 0);
    CHECK(tetracheilostoma_poly_init(&s, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_CONFIGURE, 0, 1, 1000));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_WRITE, 0, 1, 0));
    CHECK(event(&s, base, TETRACHEILOSTOMA_POLY_MIXER, 0, 1, 0));
    memset(samples, 0, sizeof(samples));
    tetracheilostoma_poly_render(&s, samples, 80);
    bool positive = false, negative = false;
    for (size_t i = 0; i < 80; ++i) { positive |= samples[2 * i] > 0; negative |= samples[2 * i] < 0; }
    CHECK(positive && negative);
    return 0;
}
