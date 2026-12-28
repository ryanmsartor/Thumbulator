// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_filter.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } \
} while (0)

enum { FRAMES = 1024, RATE = 48000 };

static void setup(thumbulator_libretro_audio_filter *filter, uint32_t cutoff, unsigned mix)
{
    thumbulator_libretro_audio_filter_init(filter, RATE);
    thumbulator_libretro_audio_filter_configure(filter, (thumbulator_audio_filter_settings){ cutoff, mix });
}

static int test_bypass_and_reconfiguration(void)
{
    static const int16_t input[] = { -32768, 32767, 1234, -2345, 0, 9, 32767, -32768 };
    int16_t output[sizeof(input) / sizeof(input[0])];
    thumbulator_libretro_audio_filter filter;
    setup(&filter, 0, 100);
    thumbulator_libretro_audio_filter_process(&filter, input, output, 4);
    CHECK(memcmp(input, output, sizeof(input)) == 0);
    memcpy(output, input, sizeof(input));
    thumbulator_libretro_audio_filter_process(&filter, output, output, 4);
    CHECK(memcmp(input, output, sizeof(input)) == 0);
    thumbulator_libretro_audio_filter_configure(&filter, (thumbulator_audio_filter_settings){ 4000, 0 });
    thumbulator_libretro_audio_filter_process(&filter, input, output, 4);
    CHECK(memcmp(input, output, sizeof(input)) == 0);
    thumbulator_libretro_audio_filter_configure(&filter, (thumbulator_audio_filter_settings){ 4000, 100 });
    thumbulator_libretro_audio_filter_process(&filter, input, output, 4);
    CHECK(output[0] == input[0] && output[1] == input[1]);
    thumbulator_libretro_audio_filter_configure(&filter, (thumbulator_audio_filter_settings){ 2000, 100 });
    thumbulator_libretro_audio_filter_process(&filter, input, output, 1);
    CHECK(output[0] == input[0] && output[1] == input[1]);
    thumbulator_libretro_audio_filter_reset(&filter);
    thumbulator_libretro_audio_filter_process(&filter, input + 2, output, 1);
    CHECK(output[0] == input[2] && output[1] == input[3]);
    return 0;
}

static int test_two_pole_response(void)
{
    int16_t input[FRAMES * 2], output[FRAMES * 2];
    thumbulator_libretro_audio_filter filter;
    int32_t single;
    uint64_t single_energy = 0, high_energy = 0, low_energy = 0;
    setup(&filter, 4000, 100);
    for (size_t i = 0; i < FRAMES; ++i) {
        input[2 * i] = i % 4 < 2 ? 24000 : -24000;
        input[2 * i + 1] = (int16_t)-input[2 * i];
    }
    thumbulator_libretro_audio_filter_process(&filter, input, output, FRAMES);
    single = input[0];
    for (size_t i = 0; i < FRAMES; ++i) {
        single += (int32_t)(((int64_t)(input[2 * i] - single) * filter.alpha_q16) / 65536);
        if (i >= 256) {
            single_energy += (uint64_t)((int64_t)single * single);
            high_energy += (uint64_t)((int64_t)output[2 * i] * output[2 * i]);
        }
        CHECK(output[2 * i] == -output[2 * i + 1]);
    }
    CHECK(high_energy * 2 < single_energy);
    setup(&filter, 4000, 100);
    for (size_t i = 0; i < FRAMES; ++i) {
        input[2 * i] = i % 48 < 24 ? 24000 : -24000;
        input[2 * i + 1] = (int16_t)-input[2 * i];
    }
    thumbulator_libretro_audio_filter_process(&filter, input, output, FRAMES);
    for (size_t i = 256; i < FRAMES; ++i)
        low_energy += (uint64_t)((int64_t)output[2 * i] * output[2 * i]);
    CHECK(low_energy > high_energy * 10);
    return 0;
}

static int test_chunks_and_mix(void)
{
    static const uint32_t cutoffs[] = { 2000, 4000, 6000, 8000, 10000, 12000, 16000 };
    static const unsigned mixes[] = { 25, 50, 75, 100 };
    int16_t input[FRAMES * 2], whole[FRAMES * 2], chunks[FRAMES * 2], mixed[FRAMES * 2];
    thumbulator_libretro_audio_filter a, b;
    for (size_t i = 0; i < FRAMES; ++i) {
        input[2 * i] = (int16_t)((int)(i * 7919u % 65536u) - 32768);
        input[2 * i + 1] = (int16_t)((int)(i * 1237u % 65536u) - 32768);
    }
    setup(&a, 2000, 100); setup(&b, 2000, 100);
    thumbulator_libretro_audio_filter_process(&a, input, whole, FRAMES);
    memcpy(chunks, input, sizeof(input));
    for (size_t pos = 0; pos < FRAMES;) {
        size_t count = FRAMES - pos < 17 ? FRAMES - pos : 17;
        thumbulator_libretro_audio_filter_process(&b, chunks + pos * 2, chunks + pos * 2, count);
        pos += count;
    }
    CHECK(memcmp(whole, chunks, sizeof(whole)) == 0);
    for (size_t cutoff = 0; cutoff < sizeof(cutoffs) / sizeof(cutoffs[0]); ++cutoff) {
        setup(&a, cutoffs[cutoff], 100);
        thumbulator_libretro_audio_filter_process(&a, input, whole, FRAMES);
        for (size_t mix = 0; mix < sizeof(mixes) / sizeof(mixes[0]); ++mix) {
            setup(&a, cutoffs[cutoff], mixes[mix]);
            thumbulator_libretro_audio_filter_process(&a, input, mixed, FRAMES);
            for (size_t i = 0; i < FRAMES * 2; ++i) {
                int32_t expected = ((int32_t)input[i] * (int32_t)(100 - mixes[mix]) +
                                    (int32_t)whole[i] * (int32_t)mixes[mix]) / 100;
                CHECK(mixed[i] == expected);
            }
        }
    }
    return 0;
}

int main(void)
{
    CHECK(test_bypass_and_reconfiguration() == 0);
    CHECK(test_two_pole_response() == 0);
    CHECK(test_chunks_and_mix() == 0);
    return 0;
}
