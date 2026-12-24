// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    static const char marker[] = "\nthumby.display.setFPS(60)";
    static const char checks[] =
        "\nassert enemy.frameCount == 6\n"
        "enemy.setFrame(3)\n"
        "assert bytes(enemy.bitmap) == bytes(enemy_bitmap_4)\n"
        "thumby.display.fill(0)\n"
        "thumby.display.drawSprite(menu)\n"
        "for y in range(40):\n"
        "    for x in range(72):\n"
        "        assert thumby.display.getPixel(x, y) == ((menu_bitmap[(y // 8) * 72 + x] >> (y % 8)) & 1)\n";
    thumby_framebuffer framebuffer;
    thumbulator_native_config config = { .framebuffer = &framebuffer };
    FILE *file;
    char *source, *cut;
    long length;
    size_t prefix;
    thumbulator_native_status status;

    if (argc != 2 || (file = fopen(argv[1], "rb")) == NULL) {
        fprintf(stderr, "Expected a readable 1nvader source path\n");
        return 1;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 ||
        length > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Unable to determine game source length\n");
        fclose(file);
        return 1;
    }
    source = malloc((size_t)length + sizeof(checks));
    if (source == NULL) {
        fclose(file);
        return 1;
    }
    prefix = fread(source, 1, (size_t)length, file);
    if (fclose(file) != 0 || prefix != (size_t)length) {
        fprintf(stderr, "Unable to read game source\n");
        free(source);
        return 1;
    }
    source[length] = '\0';
    cut = strstr(source, marker);
    if (cut == NULL) {
        fprintf(stderr, "Expected 1nvader initialization marker not found\n");
        free(source);
        return 1;
    }
    prefix = (size_t)(cut - source);
    memcpy(source + prefix, checks, sizeof(checks));
    status = thumbulator_native_run_source(&config, argv[1], source, prefix + sizeof(checks) - 1);
    free(source);
    if (status != THUMBULATOR_NATIVE_OK) {
        fprintf(stderr, "1nvader sprite initialization failed: status %d\n", (int)status);
        return 1;
    }
    return 0;
}
