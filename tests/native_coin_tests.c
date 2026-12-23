// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    static const char script[] =
        "import os, thumby\n"
        "path = os.getenv('THUMBULATOR_COIN_FILE')\n"
        "s = thumby.Sprite(40, 40, path, 10, 0, 0)\n"
        "assert s.frameCount == 16 and s.getFrame() == 0\n"
        "with open(path, 'rb') as f:\n"
        "    data = f.read()\n"
        "assert bytes(s.bitmap) == data[:200]\n"
        "s.setFrame(25)\n"
        "assert s.getFrame() == 9 and bytes(s.bitmap) == data[1800:2000]\n"
        "s.setFrame(-1)\n"
        "assert s.getFrame() == 9\n"
        "thumby.display.fill(0)\n"
        "thumby.display.drawSprite(s)\n"
        "s.file.close()\n"
        "d = thumby.display\n"
        "d.textBitmapFile = open(path, 'rb')\n"
        "d.textWidth, d.textHeight, d.textSpaceWidth = 2, 2, 1\n"
        "d.textCharCount, d.textBitmap = len(data) // 2, bytearray(2)\n"
        "d.drawText('!', 60, 0, 1)\n"
        "assert d.getPixel(60, 0) == (data[2] & 1)\n"
        "assert d.getPixel(61, 1) == ((data[3] >> 1) & 1)\n"
        "assert d.textBitmapFile.tell() == 4\n"
        "d.textBitmapFile.close()\n"
        "try:\n"
        "    thumby.Sprite(40, 40, path + '/missing')\n"
        "    assert False\n"
        "except OSError:\n"
        "    pass\n";
    const char *path = getenv("THUMBULATOR_COIN_FILE");
    unsigned char data[3200];
    thumby_framebuffer framebuffer;
    thumbulator_native_config config = { .framebuffer = &framebuffer, .allow_host_filesystem = true };
    FILE *file;
    size_t read_count;
    int x, y;
    if (path == NULL || (file = fopen(path, "rb")) == NULL) {
        fprintf(stderr, "Expected a readable Coinflip asset\n");
        return 1;
    }
    read_count = fread(data, 1, sizeof(data), file);
    if (fclose(file) != 0 || read_count != sizeof(data)) {
        fprintf(stderr, "Unable to read complete Coinflip asset\n");
        return 1;
    }
    if (thumbulator_native_run(&config, script) != THUMBULATOR_NATIVE_OK)
        return 1;
    config.allow_host_filesystem = false;
    if (thumbulator_native_run(&config,
        "import errno, os\n"
        "try:\n"
        "    open(os.getenv('THUMBULATOR_COIN_FILE'), 'rb')\n"
        "    assert False\n"
        "except OSError as e:\n"
        "    assert e.errno == errno.ENODEV\n") != THUMBULATOR_NATIVE_OK)
        return 1;
    for (y = 0; y < 40; ++y) {
        for (x = 0; x < 40; ++x) {
            int pixel;
            int expected = (data[1800 + (y / 8) * 40 + x] >> (y % 8)) & 1;
            if (!thumby_framebuffer_get(&framebuffer, x + 10, y, &pixel) || pixel != expected) {
                fprintf(stderr, "Coinflip sprite mismatch at (%d, %d)\n", x, y);
                return 1;
            }
        }
    }
    return 0;
}
