// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    char root[] = "/tmp/tetra-font-XXXXXX", path[256], empty_path[256];
    const unsigned char data[] = { 0, 0, 1, 2 };
    thumby_framebuffer framebuffer = {0};
    tetracheilostoma_config config = { .framebuffer = &framebuffer, .filesystem_root = root };
    FILE *file;
    CHECK(mkdtemp(root) != NULL);
    snprintf(path, sizeof(path), "%s/font.bin", root);
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(data, 1, sizeof(data), file) == sizeof(data) && fclose(file) == 0);
    snprintf(empty_path, sizeof(empty_path), "%s/empty.bin", root);
    file = fopen(empty_path, "wb");
    CHECK(file != NULL && fclose(file) == 0);
    CHECK(tetracheilostoma_run(&config,
        "import thumby, gc\n"
        "d=thumby.display\n"
        "d.setFont('/font.bin', 2, 2, 1)\n"
        "gc.collect()\n"
        "assert d.textCharCount == 2 and d.textBitmapFile.read(2) == bytes([0,0])\n"
        "d.drawText('!', 0, 0, 1)\n"
        "assert d.getPixel(0,0) and d.getPixel(1,1)\n"
        "try: d.setFont('/font.bin', 3, 2, 1)\n"
        "except ValueError: pass\n"
        "else: assert False\n"
        "assert d.textWidth == 2\n"
        "try: d.setFont('/missing.bin', 2, 2, 1)\n"
        "except OSError: pass\n"
        "else: assert False\n"
        "d.drawText('!', 3, 0, 1)\n"
        "assert d.getPixel(3,0) and d.getPixel(4,1)\n"
        "d.setFont('/font.bin', 2, 10, 1)\n"
        "assert d.textHeight == 10\n"
        "d.fill(0)\n"
        "d.drawText('!', 0, 0, 1)\n"
        "assert d.getPixel(0, 0) and d.getPixel(1, 1)\n"
        "assert not d.getPixel(0, 8) and not d.getPixel(1, 9)\n"
        "d.setPixel(0, 8, 1)\n"
        "d.drawText('!', 0, 0, 0)\n"
        "assert d.getPixel(0, 8) and not d.getPixel(0, 0)\n"
        "d.drawText('!', 3, -9, 1)\n"
        "assert not d.getPixel(3, 0)\n"
        "d.setFont('font.bin', 2, 2, 1)\n"
        "assert d.textBitmapSource == 'font.bin'\n"
        "d.setFont('/empty.bin', 3, 5, 1)\n"
        "assert d.textCharCount == 0 and len(d.textBitmap) == 3\n"
        "d.fill(0)\n"
        "d.drawText('0123456789', 0, 0, 1)\n"
        "assert not d.getPixel(0, 0) and not d.getPixel(2, 4)\n") == TETRACHEILOSTOMA_OK);
    CHECK(unlink(path) == 0 && unlink(empty_path) == 0 && rmdir(root) == 0);
    return 0;
}
