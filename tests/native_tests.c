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

int main(void)
{
    thumby_framebuffer buffer;
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(thumbulator_native_run(NULL, "") == THUMBULATOR_NATIVE_INVALID_ARGUMENT);
    CHECK(thumbulator_native_run(&buffer, NULL) == THUMBULATOR_NATIVE_INVALID_ARGUMENT);
    CHECK(thumbulator_native_run(&buffer, "assert sum(range(10)) == 45") == THUMBULATOR_NATIVE_OK);
    CHECK(thumbulator_native_run(&buffer, "raise ValueError('expected')") == THUMBULATOR_NATIVE_EXCEPTION);
    CHECK(thumbulator_native_run(&buffer,
          "import thumby\n"
          "d = thumby.display\n"
          "assert d.width == 72 and d.height == 40\n"
          "d.fill(0)\n"
          "d.setPixel(71, 39, 1)\n"
          "d.setPixel(72, 0, 1)\n"
          "assert d.getPixel(71, 39) == 1 and d.getPixel(-1, 0) == 0\n"
    ) == THUMBULATOR_NATIVE_OK);
    CHECK(buffer.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0x80);
    return 0;
}
