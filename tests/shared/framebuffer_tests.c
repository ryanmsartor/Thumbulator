// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "framebuffer.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static void reference_line(thumby_framebuffer *buffer, int64_t x1, int64_t y1,
                           int64_t x2, int64_t y2, int color)
{
    for (int y = 0; y < THUMBY_HEIGHT; ++y)
        for (int x = 0; x < THUMBY_WIDTH; ++x)
            if ((x1 == x2 && x == x1 && y >= (y1 < y2 ? y1 : y2) && y <= (y1 < y2 ? y2 : y1)) ||
                (y1 == y2 && y == y1 && x >= (x1 < x2 ? x1 : x2) && x <= (x1 < x2 ? x2 : x1)))
                thumby_framebuffer_set(buffer, x, y, color);
}

int main(void)
{
    static const int xs[] = { INT_MIN, -73, -1, 0, 1, 35, 70, 71, 72, 100, INT_MAX };
    static const int ys[] = { INT_MIN, -41, -1, 0, 1, 7, 8, 15, 31, 39, 40, 80, INT_MAX };
    static const int dimensions[] = { -1, 0, 1, 10 };
    thumby_framebuffer actual, expected;
    {
        uint32_t pixels[77 * THUMBY_HEIGHT];
        const size_t pitch = 77;
        for (size_t i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i) {
            actual.pixels[i] = (uint8_t)(i * 73u);
            actual.shading[i] = (uint8_t)(i * 29u);
        }
        memset(pixels, 0x5a, sizeof(pixels));
        CHECK(thumby_framebuffer_xrgb8888(&actual, pixels, pitch, 77 * THUMBY_HEIGHT));
        for (size_t y = 0; y < THUMBY_HEIGHT; ++y) {
            for (size_t x = 0; x < THUMBY_WIDTH; ++x) {
                size_t source = (y / 8) * THUMBY_WIDTH + x;
                unsigned bit = (unsigned)(y & 7u);
                unsigned color = ((actual.pixels[source] >> bit) & 1u) |
                                 (((actual.shading[source] >> bit) & 1u) << 1);
                static const uint8_t levels[4] = { 0, 255, 85, 170 };
                CHECK(pixels[y * pitch + x] == levels[color] * UINT32_C(0x00010101));
            }
            for (size_t x = THUMBY_WIDTH; x < pitch; ++x)
                CHECK(pixels[y * pitch + x] == UINT32_C(0x5a5a5a5a));
        }
    }
    for (int color = 0; color < 4; ++color) {
        for (size_t a = 0; a < sizeof(xs) / sizeof(xs[0]); ++a)
            for (size_t b = 0; b < sizeof(xs) / sizeof(xs[0]); ++b)
                for (size_t c = 0; c < sizeof(ys) / sizeof(ys[0]); ++c) {
                    memset(&actual, 0xa5, sizeof(actual)); expected = actual;
                    CHECK(thumby_framebuffer_line(&actual, xs[a], ys[c], xs[b], ys[c], color));
                    reference_line(&expected, xs[a], ys[c], xs[b], ys[c], color);
                    CHECK(memcmp(&actual, &expected, sizeof(actual)) == 0);
                }
        for (size_t a = 0; a < sizeof(ys) / sizeof(ys[0]); ++a)
            for (size_t b = 0; b < sizeof(ys) / sizeof(ys[0]); ++b)
                for (size_t c = 0; c < sizeof(xs) / sizeof(xs[0]); ++c) {
                    memset(&actual, 0x5a, sizeof(actual)); expected = actual;
                    CHECK(thumby_framebuffer_line(&actual, xs[c], ys[a], xs[c], ys[b], color));
                    reference_line(&expected, xs[c], ys[a], xs[c], ys[b], color);
                    CHECK(memcmp(&actual, &expected, sizeof(actual)) == 0);
                }
        for (int x = -2; x <= 72; x += 37)
            for (int y = -2; y <= 40; y += 21)
                for (size_t wi = 0; wi < sizeof(dimensions) / sizeof(dimensions[0]); ++wi)
                    for (size_t hi = 0; hi < sizeof(dimensions) / sizeof(dimensions[0]); ++hi) {
                        int w = dimensions[wi], h = dimensions[hi];
                        int64_t right = (int64_t)x + w - 1, bottom = (int64_t)y + h - 1;
                        memset(&actual, 0x96, sizeof(actual)); expected = actual;
                        CHECK(thumby_framebuffer_rect(&actual, x, y, w, h, color));
                        reference_line(&expected, x, y, right, y, color);
                        reference_line(&expected, right, y, right, bottom, color);
                        reference_line(&expected, x, y, x, bottom, color);
                        reference_line(&expected, x, bottom, right, bottom, color);
                        CHECK(memcmp(&actual, &expected, sizeof(actual)) == 0);
                    }
    }
    return 0;
}
