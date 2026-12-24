// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"
#include "firmware.h"
#include "buttons.h"
#include "machine.h"
#include "ssd1306.h"
#include "display.h"
#include "framebuffer.h"

#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                        \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);    \
            return 1;                                                          \
        }                                                                      \
    } while (0)

static rp2040 chip;
static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t flash_image[RP2040_FLASH_SIZE];
static uint8_t firmware_uf2[RP2040_FLASH_SIZE * 2];

/* Oracle adapts the GPL-3.0-or-later Thumby graphics routine by Mason Watmough,
 * Jason Marcum and Ben Rose. */
static int test_thumby_lines(void)
{
    thumby_framebuffer actual, expected;
    int x1, y1, x2, y2;
    for (x1 = -4; x1 <= 76; x1 += 20) {
        for (y1 = -4; y1 <= 44; y1 += 12) {
            for (x2 = -4; x2 <= 76; x2 += 20) {
                for (y2 = -4; y2 <= 44; y2 += 12) {
                    int dx = abs(x2 - x1), dy = abs(y2 - y1);
                    int sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
                    int x = x1, y = y1, error, i;
                    bool steep = dy > dx;
                    CHECK(thumby_framebuffer_fill(&actual, 0));
                    CHECK(thumby_framebuffer_fill(&expected, 0));
                    CHECK(thumby_framebuffer_line(&actual, x1, y1, x2, y2, 1));
                    if (steep) {
                        int swap = x; x = y; y = swap;
                        swap = dx; dx = dy; dy = swap;
                        swap = sx; sx = sy; sy = swap;
                    }
                    error = 2 * dy - dx;
                    for (i = 0; i < dx; ++i) {
                        CHECK(thumby_framebuffer_set(&expected, steep ? y : x, steep ? x : y, 1));
                        while (error >= 0) { y += sy; error -= 2 * dx; }
                        x += sx;
                        error += 2 * dy;
                    }
                    CHECK(thumby_framebuffer_set(&expected, x2, y2, 1));
                    CHECK(memcmp(&actual, &expected, sizeof(actual)) == 0);
                }
            }
        }
    }
    CHECK(thumby_framebuffer_fill(&actual, 0));
    CHECK(thumby_framebuffer_line(&actual, INT_MIN, 0, INT_MAX, 0, 1));
    for (x1 = 0; x1 < THUMBY_WIDTH; ++x1) CHECK(actual.pixels[x1] == 1);
    CHECK(thumby_framebuffer_fill(&actual, 0));
    CHECK(thumby_framebuffer_rect(&actual, 0, 0, 3, 3, 1));
    CHECK(actual.pixels[0] == 7 && actual.pixels[1] == 5 && actual.pixels[2] == 7);
    return 0;
}

static int test_thumby_framebuffer(void)
{
    thumby_framebuffer buffer;
    static const uint8_t bitmap[] = { 0x01, 0x80, 0x01, 0x01 };
    static const uint8_t mask[] = { 0x03, 0x01, 0x00, 0x00 };
    static const uint8_t font[] = { 0, 0, 0x03, 0x02 };
    uint32_t image[(THUMBY_WIDTH + 1) * THUMBY_HEIGHT];
    int pixel = -1;
    CHECK(!thumby_framebuffer_fill(NULL, 0));
    CHECK(!thumby_framebuffer_set(NULL, 0, 0, 1));
    CHECK(!thumby_framebuffer_get(&buffer, 0, 0, NULL));
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(thumby_framebuffer_set(&buffer, 71, 39, 1));
    CHECK(buffer.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0x80);
    CHECK(thumby_framebuffer_get(&buffer, 71, 39, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_set(&buffer, 71, 39, 2));
    CHECK(thumby_framebuffer_set(&buffer, -1, 0, 1));
    CHECK(thumby_framebuffer_get(&buffer, 72, 39, &pixel) && pixel == 0);
    CHECK(buffer.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0x80);
    CHECK(thumby_framebuffer_fill(&buffer, -1));
    CHECK(thumby_framebuffer_set(&buffer, 0, 8, 0));
    CHECK(buffer.pixels[THUMBY_WIDTH] == 0xfe && buffer.pixels[0] == 0xff);
    memset(image, 0x55, sizeof(image));
    CHECK(!thumby_framebuffer_xrgb8888(&buffer, image, THUMBY_WIDTH - 1, sizeof(image) / sizeof(image[0])));
    CHECK(!thumby_framebuffer_xrgb8888(&buffer, image, THUMBY_WIDTH + 1, THUMBY_WIDTH));
    CHECK(!thumby_framebuffer_xrgb8888(&buffer, image, SIZE_MAX, SIZE_MAX));
    CHECK(image[0] == UINT32_C(0x55555555));
    CHECK(thumby_framebuffer_xrgb8888(&buffer, image, THUMBY_WIDTH + 1, sizeof(image) / sizeof(image[0])));
    CHECK(image[0] == UINT32_C(0x00ffffff) && image[8 * (THUMBY_WIDTH + 1)] == 0);
    CHECK(image[THUMBY_WIDTH] == UINT32_C(0x55555555));
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(thumby_framebuffer_fill_rect(&buffer, -2, 38, 4, 8, 1));
    CHECK(buffer.pixels[4 * THUMBY_WIDTH] == 0xc0 &&
          buffer.pixels[4 * THUMBY_WIDTH + 1] == 0xc0 &&
          buffer.pixels[4 * THUMBY_WIDTH + 2] == 0);
    CHECK(thumby_framebuffer_fill_rect(&buffer, INT_MAX, INT_MAX, INT_MAX, INT_MAX, 1));
    CHECK(thumby_framebuffer_fill_rect(&buffer, 0, 0, -1, 10, 1));
    CHECK(buffer.pixels[0] == 0);
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(!thumby_framebuffer_blit(&buffer, bitmap, 3, 0, 0, 2, 9, -1, false, false));
    CHECK(buffer.pixels[0] == 0);
    CHECK(thumby_framebuffer_blit(&buffer, bitmap, sizeof(bitmap), -1, 0, 2, 9, -1, false, false));
    CHECK(buffer.pixels[0] == 0x80 && buffer.pixels[THUMBY_WIDTH] == 1);
    CHECK(thumby_framebuffer_fill(&buffer, 0xff));
    CHECK(thumby_framebuffer_blit(&buffer, bitmap, sizeof(bitmap), 0, 0, 2, 9, 1, true, true));
    CHECK(thumby_framebuffer_get(&buffer, 0, 1, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&buffer, 0, 2, &pixel) && pixel == 0);
    CHECK(thumby_framebuffer_fill(&buffer, 1));
    CHECK(!thumby_framebuffer_blit_mask(&buffer, bitmap, sizeof(bitmap), mask, 3,
                                        0, 0, 2, 9, false, false));
    CHECK(buffer.pixels[0] == 0xff && buffer.pixels[1] == 0xff);
    CHECK(thumby_framebuffer_blit_mask(&buffer, bitmap, sizeof(bitmap), mask, sizeof(mask),
                                       0, 0, 2, 9, false, false));
    CHECK(buffer.pixels[0] == 0xfd && buffer.pixels[1] == 0xfe);
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(!thumby_framebuffer_text(&buffer, font, 3, 2, 2, 1, (const uint8_t *)"!", 1, 0, 0, 1));
    CHECK(buffer.pixels[0] == 0);
    CHECK(thumby_framebuffer_text(&buffer, font, sizeof(font), 2, 2, 1,
                                  (const uint8_t *)"!!", 2, -1, 0, 1));
    CHECK(buffer.pixels[0] == 2 && buffer.pixels[2] == 3 && buffer.pixels[3] == 2);
    CHECK(thumby_framebuffer_text(&buffer, font, sizeof(font), 2, 2, 1,
                                  (const uint8_t *)"!", 1, 2, 0, 0));
    CHECK(buffer.pixels[2] == 0 && buffer.pixels[3] == 0 && buffer.pixels[0] == 2);
    CHECK(thumby_framebuffer_text(&buffer, font, sizeof(font), 2, 2, INT_MAX,
                                  (const uint8_t *)"!!", 2, INT_MAX, INT_MIN, 1));
    return 0;
}

static int test_ssd1306_addressing(void)
{
    ssd1306 display;
    CHECK(ssd1306_reset(NULL) == SSD1306_INVALID_ARGUMENT);
    CHECK(ssd1306_write(NULL, false, 0) == SSD1306_INVALID_ARGUMENT);
    CHECK(ssd1306_reset(&display) == SSD1306_OK);
    CHECK(!display.ram_valid[0][0]);
    CHECK(ssd1306_write(&display, false, 0x20) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 0) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x3e) == SSD1306_UNSUPPORTED);
    display.experimental_grayscale_nop = true;
    CHECK(ssd1306_write(&display, false, 0x3e) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x81) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x3e) == SSD1306_OK && display.contrast == 0x3e);
    CHECK(ssd1306_write(&display, true, 0x3e) == SSD1306_OK && display.ram[0][0] == 0x3e);
    CHECK(ssd1306_write(&display, false, 0x21) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 28) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 27) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 29) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x22) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 1) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0x12) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0x34) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0x56) == SSD1306_OK);
    CHECK(display.ram_valid[0][28] && display.ram[0][28] == 0x12);
    CHECK(display.ram_valid[0][29] && display.ram[0][29] == 0x34);
    CHECK(display.ram_valid[1][28] && display.ram[1][28] == 0x56);
    CHECK(ssd1306_write(&display, false, 0x20) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 1) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x21) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 28) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 29) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x22) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 1) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0xaa) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0xbb) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0xcc) == SSD1306_OK);
    CHECK(display.ram[0][28] == 0xaa && display.ram[1][28] == 0xbb &&
          display.ram[0][29] == 0xcc);
    CHECK(ssd1306_write(&display, false, 0x20) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 2) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x3e) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 0xb2) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x11) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x0d) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0xdd) == SSD1306_OK);
    CHECK(display.column == 28 && display.page == 2 &&
          display.ram_valid[2][29] && display.ram[2][29] == 0xdd);
    CHECK(ssd1306_write(&display, false, 0xad) == SSD1306_UNSUPPORTED);
    display.ssd1315_iref_enabled = true;
    CHECK(ssd1306_write(&display, false, 0xad) == SSD1306_OK);
    CHECK(ssd1306_write(&display, true, 0x30) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 0x21) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 0x30) == SSD1306_OK && display.ssd1315_iref == 0x30);
    CHECK(ssd1306_write(&display, false, 0xad) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0x20) == SSD1306_OK && display.ssd1315_iref == 0x20);
    CHECK(ssd1306_write(&display, false, 0xad) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0) == SSD1306_OK && display.ssd1315_iref == 0);
    CHECK(ssd1306_write(&display, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 14) == SSD1306_UNSUPPORTED);
    CHECK(display.arguments_remaining == 1 && display.multiplex == 63);
    display.experimental_short_multiplex = true;
    CHECK(ssd1306_write(&display, false, 64) == SSD1306_UNSUPPORTED);
    CHECK(ssd1306_write(&display, false, 1) == SSD1306_OK && display.multiplex == 1);
    CHECK(ssd1306_write(&display, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 0) == SSD1306_OK && display.multiplex == 0);
    display.experimental_short_multiplex = false;
    CHECK(ssd1306_write(&display, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display, false, 15) == SSD1306_OK && display.multiplex == 15);
    CHECK(ssd1306_write(&display, false, 0xaf) == SSD1306_OK && display.display_on);
    CHECK(ssd1306_reset(&display) == SSD1306_OK && !display.ram_valid[0][28]);
    return 0;
}

static int test_thumby_display_snapshot(void)
{
    thumby_display display;
    thumby_framebuffer frame;
    unsigned page, column;
    CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_set_experimental_ssd1315_iref(NULL, true) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_set_experimental_ssd1315_iref(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xad) == SSD1306_OK);
    CHECK(thumby_display_set_experimental_ssd1315_iref(&display, false) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(ssd1306_write(&display.controller, false, 0x10) == SSD1306_OK);
    CHECK(thumby_display_set_experimental_ssd1315_iref(&display, false) == THUMBY_DISPLAY_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xad) == SSD1306_UNSUPPORTED);
    CHECK(thumby_display_set_experimental_short_multiplex(NULL, true) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_set_experimental_grayscale_nop(NULL, true) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_set_experimental_grayscale_nop(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xa8) == SSD1306_OK);
    CHECK(thumby_display_set_experimental_grayscale_nop(&display, false) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, false) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(ssd1306_write(&display.controller, false, 1) == SSD1306_OK);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, false) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(ssd1306_write(&display.controller, false, 0xaf) == SSD1306_OK);
    memset(&frame, 0xaa, sizeof(frame));
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(frame.pixels[0] == 0xaa && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0xaa);
    CHECK(ssd1306_write(&display.controller, false, 0xae) == SSD1306_OK);
    memset(&frame, 0xaa, sizeof(frame));
    CHECK(thumby_display_snapshot(NULL, &frame) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_snapshot(&display, NULL) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0);
    CHECK(ssd1306_write(&display.controller, false, 0xa1) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xc8) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 39) == SSD1306_OK);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, false) == THUMBY_DISPLAY_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xaf) == SSD1306_OK);
    memset(&frame, 0xaa, sizeof(frame));
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(frame.pixels[0] == 0xaa && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0xaa);
    for (page = 0; page < THUMBY_HEIGHT / 8; ++page) {
        for (column = 0; column < THUMBY_WIDTH; ++column) {
            display.controller.ram[page][column + 28] = (uint8_t)(page + column);
            display.controller.ram_valid[page][column + 28] = true;
        }
    }
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 75);
    CHECK(ssd1306_write(&display.controller, false, 0xa7) == SSD1306_OK);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0xff && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == (uint8_t)~75);
    CHECK(ssd1306_write(&display.controller, false, 0xa5) == SSD1306_OK);
    display.controller.ram_valid[0][28] = false;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK && frame.pixels[0] == 0xff);
    CHECK(ssd1306_write(&display.controller, false, 0xa0) == SSD1306_OK);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK && frame.pixels[0] == 0xff);
    CHECK(ssd1306_write(&display.controller, false, 0xa4) == SSD1306_OK);
    memset(&frame, 0xaa, sizeof(frame));
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(frame.pixels[0] == 0xaa);
    display.controller.ram_valid[0][28] = true;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == (uint8_t)~71 && frame.pixels[THUMBY_WIDTH - 1] == 0xff);
    return 0;
}

static int test_thumby_display_mapping(void)
{
    thumby_display display;
    thumby_framebuffer frame;
    unsigned page, column;
    CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
    for (page = 0; page < 8; ++page)
        for (column = 0; column < 128; ++column)
            display.controller.ram_valid[page][column] = true;
    display.controller.segment_remap = true;
    display.controller.com_remap = true;
    display.controller.display_on = true;
    display.controller.multiplex = 56;
    display.controller.display_offset = 47;
    display.controller.ram[0][28] = 1;
    display.controller.ram[4][28] = 0x80;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 1 && frame.pixels[4 * THUMBY_WIDTH] == 0x80);
    display.controller.start_line = 63;
    display.controller.ram[7][28] = 0x80;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 3 && frame.pixels[4 * THUMBY_WIDTH] == 0);
    display.controller.start_line = 0;
    display.controller.display_offset = 40;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0x80 && frame.pixels[1] == 0);
    display.controller.ram_valid[0][28] = false;
    memset(&frame, 0x55, sizeof(frame));
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(frame.pixels[0] == 0x55 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0x55);
    display.controller.entire_display_on = true;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0x80 && frame.pixels[THUMBY_WIDTH] == 0xff);
    display.controller.entire_display_on = false;
    display.controller.ram_valid[0][28] = true;
    display.controller.display_offset = 0;
    display.controller.multiplex = 39;
    display.controller.com_remap = false;
    display.controller.ram[1][29] = 1;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 1 && frame.pixels[4 * THUMBY_WIDTH] == 0x80);
    CHECK(frame.pixels[THUMBY_WIDTH + 1] == 0 && frame.pixels[3 * THUMBY_WIDTH + 1] == 0x80);
    display.controller.segment_remap = false;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[3 * THUMBY_WIDTH + THUMBY_WIDTH - 2] == 0x80 &&
          frame.pixels[3 * THUMBY_WIDTH + 1] == 0);
    display.controller.segment_remap = true;
    CHECK(thumby_display_set_experimental_short_multiplex(&display, true) == THUMBY_DISPLAY_OK);
    display.controller.com_remap = true;
    display.controller.multiplex = 1;
    display.controller.display_offset = 47;
    display.controller.ram_valid[0][28] = false;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0);
    display.controller.display_offset = 40;
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(frame.pixels[0] == 0 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0);
    display.controller.display_offset = 0;
    memset(&frame, 0x55, sizeof(frame));
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(frame.pixels[0] == 0x55 && frame.pixels[THUMBY_FRAMEBUFFER_SIZE - 1] == 0x55);
    return 0;
}

static void put16(uint32_t address, uint16_t value)
{
    rom[address] = (uint8_t)value;
    rom[address + 1] = (uint8_t)(value >> 8);
}

static void put32(uint32_t address, uint32_t value)
{
    put16(address, (uint16_t)value);
    put16(address + 2, (uint16_t)(value >> 16));
}

static void put_le32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

typedef struct {
    uint32_t address;
    uint32_t value;
    unsigned reads;
    unsigned writes;
    rp2040_status result;
} reserved_probe;

static rp2040_status reserved_probe_read(void *context, uint32_t address, uint32_t *value)
{
    reserved_probe *probe = context;
    probe->address = address;
    ++probe->reads;
    *value = probe->value;
    return probe->result;
}

static rp2040_status reserved_probe_write(void *context, uint32_t address, uint32_t value)
{
    reserved_probe *probe = context;
    probe->address = address;
    probe->value = value;
    ++probe->writes;
    return probe->result;
}

static rp2040_status experimental_clock_read(void *context, uint32_t address, uint32_t *value)
{
    reserved_probe *probe = context;
    if (address != RP2040_CLOCKS_BASE + 0x4c) return RP2040_UNMAPPED_READ;
    ++probe->reads;
    *value = 0;
    return RP2040_OK;
}

static rp2040_status experimental_clock_write(void *context, uint32_t address, uint32_t value)
{
    reserved_probe *probe = context;
    if (address != RP2040_CLOCKS_BASE + 0x4c) return RP2040_UNMAPPED_WRITE;
    ++probe->writes;
    probe->value = value;
    return RP2040_OK;
}

static rp2040_status experimental_slots_write(void *context, uint32_t address, uint32_t value)
{
    reserved_probe *probe = context;
    if (address == RP2040_USBCTRL_REGS_BASE + 0x88 && value == 0) {
        ++probe->address;
        return RP2040_OK;
    }
    return experimental_clock_write(context, address, value);
}

static int test_reserved_handlers(void)
{
    reserved_probe probe = { 0, 0x1234, 0, 0, RP2040_OK };
    uint32_t value;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x4c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_set_reserved_handlers(NULL, reserved_probe_read, reserved_probe_write, &probe) ==
          RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_reserved_handlers(&chip, reserved_probe_read, reserved_probe_write, &probe) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x4c, &value) == RP2040_OK &&
          value == 0x1234 && probe.reads == 1);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x4c, 0x56) == RP2040_OK &&
          probe.writes == 1 && probe.value == 0x56);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x88, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(probe.writes == 1);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x88, 0x78) == RP2040_OK &&
          probe.address == RP2040_USBCTRL_REGS_BASE + 0x88 && probe.value == 0x78);
    probe.result = RP2040_INPUT_UNAVAILABLE;
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x4c, &value) == RP2040_INPUT_UNAVAILABLE &&
          chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x4c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x4c, &value) == RP2040_UNMAPPED_READ);
    return 0;
}

static int test_gpio_irq_events(void)
{
    uint32_t value;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    put32(4 * (16 + 13), 0x201);
    put16(0x200, 0x4770); /* BX lr */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_IO_BANK0) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x100, 8) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, UINT32_C(1) << 13) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0xf0, &value) == RP2040_OK && value == 0x1111111a);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x120, &value) == RP2040_OK && value == 8);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 29 && chip.cpu.registers[15] == 0x200);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0xf0, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0xf0, &value) == RP2040_OK && value == 0x11111112);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 0 && chip.cpu.registers[15] == 0x100);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0xf0, &value) == RP2040_OK && value == 0x11111115);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x1000 + 0x100, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x100, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x2100, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x100, &value) == RP2040_OK && value == 8);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x14c, 1) == RP2040_OK);
    chip.cpu.interrupt_pending = 0;
    chip.core1.interrupt_pending = 0;
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK((chip.cpu.interrupt_pending & (1u << 13)) == 0);
    CHECK((chip.core1.interrupt_pending & (1u << 13)) != 0);
    CHECK(rp2040_set_gpio_inputs(&chip, UINT32_C(1) << 29) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0xfc, &value) == RP2040_OK &&
          (value & 0x00f00000u) == 0x00a00000u);
    return 0;
}

static int test_core1_dormant_reset(void)
{
    uint32_t value;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_core1_dormant(NULL, true) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_set_experimental_core1_dormant(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_OK && value == 0x10000);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 4, 0x8000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_OK && value == 0x10000);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x1004, 0x10000) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_set_experimental_core1_dormant(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_UNMAPPED_READ);
    return 0;
}

static int test_editor_flash_program(void)
{
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    put16(0x23ac, 0xbe1b);
    put16(0x23ae, 0x4770);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_writable(NULL, flash_image, sizeof(flash_image)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_writable(&chip, NULL, sizeof(flash_image)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_writable(&chip, flash_image, sizeof(flash_image) - 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_writable(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(chip.flash.writable_image == flash_image);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(chip.flash.writable_image == NULL);
    CHECK(rp2040_set_experimental_editor_flash_program(NULL, flash_image, sizeof(flash_image)) ==
          RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_experimental_editor_flash_program(&chip, flash_image, sizeof(flash_image)) ==
          RP2040_UNSUPPORTED_PERIPHERAL);
    chip.bootrom[0xb6] = 'R';
    chip.bootrom[0xb7] = 'P';
    chip.bootrom[0xb8] = 0xad;
    chip.bootrom[0xb9] = 0x23;
    CHECK(rp2040_set_experimental_editor_flash_program(&chip, NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_experimental_editor_flash_program(&chip, flash_image, sizeof(flash_image) - 1) ==
          RP2040_INVALID_ARGUMENT);
    chip.cpu.registers[15] = 0x23ac;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(rp2040_set_experimental_editor_flash_program(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    chip.sram[0] = 0x12;
    chip.sram[1] = 0x34;
    flash_image[0x100] = 0;
    flash_image[0x101] = 0;
    chip.cpu.registers[0] = 0x100;
    chip.cpu.registers[1] = RP2040_SRAM_BASE;
    chip.cpu.registers[2] = 2;
    chip.cpu.registers[14] = 0x101;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x23ae);
    CHECK(flash_image[0x100] == 0x12 && flash_image[0x101] == 0x34);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[15] = 0x23ac;
    chip.cpu.registers[0] = RP2040_FLASH_SIZE - 1;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_PERIPHERAL && chip.cpu.registers[15] == 0x23ac);
    chip.cpu.registers[0] = 0x100;
    chip.cpu.registers[1] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 1;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_PERIPHERAL && flash_image[0x100] == 0x12);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(rp2040_set_experimental_editor_flash_program(&chip, NULL, 0) == RP2040_OK);
    return 0;
}

static int test_thumby_machine(void)
{
    static thumby_machine machine;
    const thumby_machine_timing stopped = { 0, 0, 0 };
    const thumby_machine_timing ticking = { 1, 2, 1 };
    size_t completed;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    put16(0x100, 0x2001); /* movs r0, #1 */
    put16(0x102, 0x3001); /* adds r0, #1 */
    put16(0x104, 0xde00); /* undefined */
    CHECK(thumby_machine_init(NULL, rom, sizeof(rom), flash_image, sizeof(flash_image)) ==
          THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom) - 1, flash_image, sizeof(flash_image)) ==
          THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) ==
          THUMBY_MACHINE_OK);
    CHECK(machine.chip.flash.image == flash_image && machine.chip.cpu.registers[15] == 0x100);
    CHECK(thumby_machine_step(NULL, 0) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK && machine.chip.cpu.registers[0] == 1);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK && machine.chip.cpu.registers[0] == 2);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_CPU_ERROR);
    CHECK(machine.cpu_status == RP2040_UNSUPPORTED_INSTRUCTION && machine.chip.cpu.registers[15] == 0x104);
    put16(0x100, 0xbf40); /* sev */
    put16(0x102, 0xbf20); /* consume event */
    put16(0x104, 0xbf20); /* wait */
    put16(0x106, 0x2107); /* movs r1, #7 */
    put16(0x108, 0xde00); /* undefined */
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run(&machine, 0, 0, &stopped, &completed) == THUMBY_MACHINE_OK && completed == 0);
    CHECK(thumby_machine_run(&machine, 2, 0, &stopped, &completed) == THUMBY_MACHINE_OK && completed == 2);
    CHECK(thumby_machine_run(&machine, 3, 0, &stopped, &completed) == THUMBY_MACHINE_WAITING && completed == 1);
    CHECK(machine.chip.cpu.registers[15] == 0x106 && machine.cpu_status == RP2040_WAITING_EVENT);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x60, 12) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x64, 3) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.timer_time == 1 && machine.chip.peripherals.divider.cycles_remaining == 6);
    CHECK(rp2040_send_event(&machine.chip) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, 4, 0, &ticking, &completed) == THUMBY_MACHINE_CPU_ERROR && completed == 1);
    CHECK(machine.chip.cpu.registers[1] == 7 && machine.cpu_status == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(machine.chip.peripherals.timer_time == 2 && machine.chip.peripherals.divider.cycles_remaining == 4);
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, NULL) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_advance(&machine, NULL) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_set_experimental_dma(NULL, true) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA | RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 0x24, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE, RP2040_SRAM_BASE) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 4, RP2040_SPI0_BASE + 8) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 8, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x10, 0x80011) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.dma[0].transfer_count == 2);
    CHECK(thumby_machine_set_experimental_dma(&machine, true) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_advance(&machine, &stopped) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.dma[0].transfer_count == 2);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.dma[0].transfer_count == 0 && machine.chip.peripherals.spi[0].tx_count == 2);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_CLOCK_ERROR);
    CHECK(machine.clock_status == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(!machine.experimental_dma);
    machine.chip.peripherals.spi[0].tx_count = 1;
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, &completed) == THUMBY_MACHINE_DISPLAY_ERROR && completed == 1);
    CHECK(machine.chip.cpu.registers[15] == 0x102 && machine.display_status == THUMBY_DISPLAY_SPI_ERROR);
    put16(0x100, 0x6848); /* ldr r0, [r1, #4] */
    put16(0x102, 0x6848);
    put16(0x104, 0x6848);
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0) == RP2040_OK);
    machine.chip.cpu.registers[1] = RP2040_SIO_BASE;
    CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_A, 1u << 15) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_ALL + 1, 0) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK((machine.chip.cpu.registers[0] & ((1u << 27) | (1u << 24) | (1u << 15))) ==
          ((1u << 24) | (1u << 15)));
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x14, 1u << 20) == RP2040_OK);
    CHECK(!machine.chip.peripherals.gpio_inputs_configured);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK((machine.chip.cpu.registers[0] & ((1u << 27) | (1u << 24) | (1u << 15))) ==
          ((1u << 24) | (1u << 15)));
    CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_B, 1u << 15) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK((machine.chip.cpu.registers[0] & ((1u << 27) | (1u << 24) | (1u << 15))) ==
          ((1u << 27) | (1u << 15)));
    CHECK(thumby_machine_set_experimental_clock_mux(NULL, true) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(!machine.experimental_clock_mux);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x30, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(!machine.chip.peripherals.clock_selected_configured[RP2040_CLOCK_REF] &&
          !machine.chip.peripherals.clock_selected_configured[RP2040_CLOCK_SYS]);
    CHECK(thumby_machine_set_experimental_clock_mux(&machine, true) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_advance(&machine, &stopped) == THUMBY_MACHINE_OK);
    CHECK(!machine.chip.peripherals.clock_selected_configured[RP2040_CLOCK_REF]);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.clock_selected[RP2040_CLOCK_REF] == 4 &&
          machine.chip.peripherals.clock_selected[RP2040_CLOCK_SYS] == 2);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 0) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.peripherals.clock_selected[RP2040_CLOCK_SYS] == 0);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x30, 3) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &ticking) == THUMBY_MACHINE_CLOCK_ERROR &&
          machine.clock_status == RP2040_UNSUPPORTED_PERIPHERAL);
    return 0;
}

static int test_machine_display_path(void)
{
    static thumby_machine machine;
    static uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    static const uint8_t commands[] = { 0xa1, 0xc8, 0xa8, 39, 0x20, 0, 0x21, 28, 99,
                                        0x22, 0, 4, 0xaf };
    const thumby_machine_timing stopped = { 0, 0, 0 };
    thumby_framebuffer frame;
    const uint32_t controls = (1u << 16) | (1u << 17) | (1u << 20);
    size_t i, completed;
    uint32_t pc = 0x100, input_program;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, pc | 1);
    for (i = 0; i < sizeof(commands); ++i) {
        put16(pc, (uint16_t)(0x2000u | commands[i])); /* movs r0, #command */
        put16(pc + 2, 0x6008); /* str r0, [r1] */
        pc += 4;
    }
    for (i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i) {
        put16(pc, 0x2080); /* movs r0, #0x80 */
        put16(pc + 2, 0x6008);
        pc += 4;
    }
    input_program = pc;
    put16(pc, 0x6810);      /* ldr r0, [r2] */
    put16(pc + 2, 0x4218);  /* tst r0, r3 */
    put16(pc + 4, 0xd002);  /* beq pressed */
    put16(pc + 6, 0x20a4);  /* movs r0, #0xa4 */
    put16(pc + 8, 0x6008);  /* str r0, [r1] */
    put16(pc + 10, 0xe001); /* b end */
    put16(pc + 12, 0x20a5); /* pressed: movs r0, #0xa5 */
    put16(pc + 14, 0x6008); /* str r0, [r1] */
    put16(pc + 16, 0xbf20); /* wfe */
    put16(pc + 18, 0xbf00); /* nop */
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0 | RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    for (i = 16; i <= 20; ++i)
        CHECK(rp2040_write32(&machine.chip, RP2040_IO_BANK0_BASE + (uint32_t)i * 8 + 4,
                             i == 18 || i == 19 ? 1 : 5) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x24, controls) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x14, 1u << 20) == RP2040_OK);
    machine.chip.cpu.registers[1] = RP2040_SPI0_BASE + 8;
    CHECK(thumby_machine_run(&machine, sizeof(commands) * 2, 0, &stopped, &completed) == THUMBY_MACHINE_OK);
    CHECK(completed == sizeof(commands) * 2);
    CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x14, 1u << 17) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, THUMBY_FRAMEBUFFER_SIZE * 2, 0, &stopped, &completed) == THUMBY_MACHINE_OK);
    CHECK(completed == THUMBY_FRAMEBUFFER_SIZE * 2);
    CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumby_framebuffer_xrgb8888(&frame, pixels, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT));
    for (i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i)
        CHECK(pixels[i] == ((i / THUMBY_WIDTH) % 8 == 7 ? UINT32_C(0x00ffffff) : 0));
    CHECK(rp2040_write32(&machine.chip, RP2040_SIO_BASE + 0x18, 1u << 17) == RP2040_OK);
    machine.chip.cpu.registers[2] = RP2040_SIO_BASE + 4;
    machine.chip.cpu.registers[3] = 1u << 27;
    CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_A, 0) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run(&machine, 5, 0, &stopped, &completed) == THUMBY_MACHINE_OK && completed == 5);
    CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumby_framebuffer_xrgb8888(&frame, pixels, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT));
    for (i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i)
        CHECK(pixels[i] == UINT32_C(0x00ffffff));
    machine.chip.cpu.registers[15] = input_program;
    CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run(&machine, 6, 0, &stopped, &completed) == THUMBY_MACHINE_OK && completed == 6);
    CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumby_framebuffer_xrgb8888(&frame, pixels, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT));
    for (i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i)
        CHECK(pixels[i] == ((i / THUMBY_WIDTH) % 8 == 7 ? UINT32_C(0x00ffffff) : 0));
    CHECK(rp2040_send_event(&machine.chip) == RP2040_OK);
    machine.chip.cpu.registers[15] = input_program + 16;
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    machine.chip.cpu.registers[15] = input_program + 16;
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 8, 0xa5) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, &completed) == THUMBY_MACHINE_WAITING);
    CHECK(completed == 0 && machine.display.controller.entire_display_on &&
          machine.chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 8, 0x3e) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, &completed) == THUMBY_MACHINE_DISPLAY_ERROR);
    CHECK(completed == 0 && machine.display.rejected_frame == 0x3e &&
          machine.chip.peripherals.spi[0].tx_count == 1);
    CHECK(rp2040_spi_exchange(&machine.chip, 0, 0) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&machine.chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 8, 0xa4) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, &completed) == THUMBY_MACHINE_WAITING);
    CHECK(completed == 0 && !machine.display.controller.entire_display_on);
    machine.chip.cpu.event_pending = true;
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI0_BASE + 8, 0x3e) == RP2040_OK);
    CHECK(thumby_machine_run(&machine, 1, 0, &stopped, &completed) == THUMBY_MACHINE_DISPLAY_ERROR);
    CHECK(completed == 1 && machine.display.rejected_frame == 0x3e);
    return 0;
}

static int test_thumby_button_gpio(void)
{
    uint32_t levels = UINT32_MAX;
    const uint32_t all_pins = (1u << 3) | (1u << 4) | (1u << 5) |
                              (1u << 6) | (1u << 24) | (1u << 27);
    CHECK(!thumby_button_gpio_levels(0, 0, NULL));
    CHECK(!thumby_button_gpio_levels(THUMBULATOR_BUTTON_ALL + 1, 0, &levels) && levels == UINT32_MAX);
    CHECK(!thumby_button_gpio_levels(0, 1u << 30, &levels) && levels == UINT32_MAX);
    CHECK(thumby_button_gpio_levels(0, 1u << 15, &levels) && levels == (all_pins | (1u << 15)));
    CHECK(thumby_button_gpio_levels(THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_LEFT |
                                    THUMBULATOR_BUTTON_DOWN, 1u << 15, &levels));
    CHECK(levels == ((all_pins | (1u << 15)) & ~((1u << 27) | (1u << 3) | (1u << 6))));
    CHECK(thumby_button_gpio_levels(THUMBULATOR_BUTTON_ALL, all_pins | (1u << 15), &levels));
    CHECK(levels == 1u << 15);
    return 0;
}

static int test_firmware_uf2(void)
{
    uint8_t swap[512];
    unsigned i;

    memset(firmware_uf2, 0, sizeof(firmware_uf2));
    for (i = 0; i < RP2040_FLASH_SIZE / 256; ++i) {
        uint8_t *block = firmware_uf2 + i * 512;
        put_le32(block, UINT32_C(0x0a324655));
        put_le32(block + 4, UINT32_C(0x9e5d5157));
        put_le32(block + 8, 0x2000);
        put_le32(block + 12, RP2040_XIP_BASE + i * 256);
        put_le32(block + 16, 256);
        put_le32(block + 20, i);
        put_le32(block + 24, RP2040_FLASH_SIZE / 256);
        put_le32(block + 28, UINT32_C(0xe48bff56));
        memset(block + 32, (int)(i & 0xff), 256);
        put_le32(block + 508, UINT32_C(0x0ab16f30));
    }
    memcpy(swap, firmware_uf2, sizeof(swap));
    memcpy(firmware_uf2, firmware_uf2 + 512, sizeof(swap));
    memcpy(firmware_uf2 + 512, swap, sizeof(swap));
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_OK);
    CHECK(flash_image[0] == 0 && flash_image[256] == 1 &&
          flash_image[RP2040_FLASH_SIZE - 1] == 0xff);
    CHECK(thumby_firmware_decode_uf2(NULL, sizeof(firmware_uf2), flash_image,
                                     sizeof(flash_image)) == THUMBY_FIRMWARE_INVALID_ARGUMENT);
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     firmware_uf2 + 512, RP2040_FLASH_SIZE) == THUMBY_FIRMWARE_INVALID_ARGUMENT);
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2) - 1,
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_INVALID_UF2);
    flash_image[0] = 0x55;
    memcpy(firmware_uf2 + 512, firmware_uf2, 512);
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_INVALID_UF2);
    CHECK(flash_image[0] == 0x55);
    memcpy(firmware_uf2 + 512, swap, sizeof(swap));
    firmware_uf2[28] ^= 1;
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_INVALID_UF2);
    CHECK(flash_image[0] == 0x55);
    return 0;
}

static void new_rom(void)
{
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 1);
    put32(4, 0x101);
}

static int test_reset_and_memory(void)
{
    uint32_t value = 0;
    uint16_t halfword;
    uint8_t byte;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom) - 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(chip.cpu.registers[13] == RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4);
    CHECK(chip.cpu.registers[15] == 0x100);
    CHECK(rp2040_read32(&chip, 4, &value) == RP2040_OK && value == 0x101);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, 0x78563412) == RP2040_OK);
    CHECK(chip.sram[0] == 0x12 && chip.sram[3] == 0x78);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE, &value) == RP2040_OK);
    CHECK(value == 0x78563412);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4, 42) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + RP2040_SRAM_SIZE, &value) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 1, &value) == RP2040_UNALIGNED_ACCESS);
    CHECK(rp2040_write32(&chip, 0, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read8(&chip, RP2040_SIO_BASE + 3, &byte) == RP2040_OK && byte == 0);
    CHECK(rp2040_read16(&chip, RP2040_SIO_BASE + 2, &halfword) == RP2040_OK && halfword == 0);
    CHECK(rp2040_read16(&chip, RP2040_SIO_BASE + 1, &halfword) == RP2040_UNALIGNED_ACCESS);
    CHECK(rp2040_read8(&chip, RP2040_SIO_BASE + 4, &byte) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE, &value) == RP2040_OK && value == 0x78563412);
    put32(4, 0x100);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_INVALID_RESET_VECTOR);
    CHECK(chip.fault_address == 4);
    return 0;
}

static int test_vector_table_offset(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_VTOR, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_VTOR, 0x200012ff) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_VTOR, &value) == RP2040_OK && value == 0x20001200);
    CHECK(rp2040_write32(&chip, RP2040_VTOR + 0x1000, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_VTOR, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_interrupt_priorities(void)
{
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_NVIC_IPR_BASE + 4 * i, &value) == RP2040_OK && value == 0);
        CHECK(rp2040_write32(&chip, RP2040_NVIC_IPR_BASE + 4 * i, UINT32_MAX) == RP2040_OK);
        CHECK(rp2040_read32(&chip, RP2040_NVIC_IPR_BASE + 4 * i, &value) == RP2040_OK &&
              value == UINT32_C(0xc0c0c0c0));
    }
    CHECK(rp2040_write32(&chip, RP2040_NVIC_IPR_BASE + 12, 0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_IPR_BASE + 12, &value) == RP2040_OK && value == 0x00004040);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_IPR_BASE + 0x20, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_IPR_BASE + 12, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_interrupt_pending(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 0x80000005) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 0x10) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ICPR, &value) == RP2040_OK && value == UINT32_C(0x80000015));
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 0x80000004) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 0x11);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 0x11);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ICPR, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_interrupt_enable(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0xbf00); /* NOP */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, 0x10) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ICER, &value) == RP2040_OK && value == 0x15);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICER, 4) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISER, &value) == RP2040_OK && value == 0x11);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 4) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x102);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 1) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_EXCEPTION);
    CHECK(chip.fault_address == 0x102 && chip.cpu.registers[15] == 0x102);
    chip.cpu.primask = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x104);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISER, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_interrupt_mask(void)
{
    new_rom();
    put16(0x100, 0xf3ef); put16(0x102, 0x8010); /* MRS r0, PRIMASK */
    put16(0x104, 0xb672); /* CPSID i */
    put16(0x106, 0xf3ef); put16(0x108, 0x8c10); /* MRS r12, PRIMASK */
    put16(0x10a, 0xf380); put16(0x10c, 0x8810); /* MSR PRIMASK, r0 */
    put16(0x10e, 0xf381); put16(0x110, 0x8810); /* MSR PRIMASK, r1 */
    put16(0x112, 0xb662); /* CPSIE i */
    put16(0x114, 0xf3ef); put16(0x116, 0x8f10); /* Invalid PC destination */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.negative = chip.cpu.zero = chip.cpu.carry = chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.primask);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[12] == 1);
    CHECK(rp2040_step(&chip) == RP2040_OK && !chip.cpu.primask);
    chip.cpu.registers[1] = UINT32_MAX;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.primask);
    CHECK(rp2040_step(&chip) == RP2040_OK && !chip.cpu.primask);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[15] == 0x114);
    chip.cpu.primask = true;
    CHECK(rp2040_reset(&chip) == RP2040_OK && !chip.cpu.primask);
    return 0;
}

static int test_interrupt_entry_and_return(void)
{
    uint32_t original_sp;
    uint32_t value;
    new_rom();
    put16(0x100, 0xbf00);
    put16(0x102, 0xf3ef); put16(0x104, 0x8205); /* MRS r2, IPSR */
    put32(4 * 16, 0x201);
    put32(4 * 18, 0x221);
    put16(0x200, 0x2009); /* MOVS r0, #9 */
    put16(0x202, 0x4770); /* BX lr */
    put16(0x220, 0xf3ef); put16(0x222, 0x8205); /* MRS r2, IPSR */
    put16(0x224, 0xb500); /* PUSH {lr} */
    put16(0x226, 0xbd00); /* POP {pc} */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    original_sp = chip.cpu.registers[13];
    chip.cpu.registers[0] = 0x1234;
    chip.cpu.registers[14] = 0x777;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    CHECK(rp2040_write32(&chip, RP2040_NVIC_IPR_BASE, 0x80) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 5) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.active_exception == 18 && chip.cpu.registers[15] == 0x220);
    CHECK(chip.cpu.registers[13] == (original_sp - 32u - 4u));
    CHECK(rp2040_read32(&chip, chip.cpu.registers[13] + 24, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_read32(&chip, chip.cpu.registers[13] + 28, &value) == RP2040_OK &&
          value == UINT32_C(0xa1000200));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 18);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x226);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 0);
    CHECK(chip.cpu.registers[13] == original_sp && chip.cpu.registers[15] == 0x100);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 16);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 9);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 0);
    CHECK(chip.cpu.registers[0] == 0x1234 && chip.cpu.registers[14] == 0x777);
    CHECK(chip.cpu.registers[13] == original_sp && chip.cpu.registers[15] == 0x100);
    CHECK(chip.cpu.negative && chip.cpu.carry && !chip.cpu.zero && !chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x102);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0);
    return 0;
}

static int test_nested_interrupts(void)
{
    uint32_t nested_sp;
    new_rom();
    put32(4 * (16 + 13), 0x201);
    put32(4 * (16 + 5), 0x221);
    put16(0x200, 0x4770); /* BX lr */
    put16(0x220, 0x4770); /* BX lr */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_IPR_BASE + 12, 0x0000c000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, (UINT32_C(1) << 13) | (UINT32_C(1) << 5)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, UINT32_C(1) << 13) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 29 &&
          chip.cpu.registers[15] == 0x200);
    nested_sp = chip.cpu.registers[13];
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, UINT32_C(1) << 5) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 21 &&
          chip.cpu.registers[15] == 0x220 && chip.cpu.registers[13] < nested_sp);
    CHECK(chip.cpu.registers[14] == UINT32_C(0xfffffff1));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 29 &&
          chip.cpu.registers[15] == 0x200 && chip.cpu.registers[13] == nested_sp);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 0 &&
          chip.cpu.registers[15] == 0x100);
    return 0;
}

static int test_data_memory_barrier(void)
{
    new_rom();
    put16(0x100, 0xf3bf);
    put16(0x102, 0x8f5f); /* DMB SY */
    put16(0x104, 0xf3bf);
    put16(0x106, 0x8f4f); /* DSB SY */
    put16(0x108, 0xf3bf);
    put16(0x10a, 0x8f6f); /* ISB SY */
    put16(0x10c, 0xf3bf);
    put16(0x10e, 0x8f50);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x12345678;
    chip.cpu.negative = chip.cpu.zero = chip.cpu.carry = chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[0] == 0x12345678 && chip.cpu.registers[15] == 0x104);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x108);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x10c);
    CHECK(chip.cpu.registers[0] == 0x12345678);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[15] == 0x10c && chip.fault_address == 0x10c);
    chip.cpu.registers[15] = RP2040_BOOTROM_SIZE - 2;
    chip.bootrom[RP2040_BOOTROM_SIZE - 2] = 0xbf;
    chip.bootrom[RP2040_BOOTROM_SIZE - 1] = 0xf3;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.cpu.registers[15] == RP2040_BOOTROM_SIZE - 2);
    CHECK(chip.fault_address == RP2040_BOOTROM_SIZE);
    return 0;
}

static int test_write_main_stack_pointer(void)
{
    uint32_t original_sp;
    new_rom();
    put16(0x100, 0xf382); /* MSR MSP, r2 */
    put16(0x102, 0x8808);
    put16(0x104, 0xf382); /* Unsupported special register. */
    put16(0x106, 0x8809);
    put16(0x108, 0xf38f); /* PC is not a valid source. */
    put16(0x10a, 0x8808);
    put16(RP2040_BOOTROM_SIZE - 2, 0xf382);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[2] = 0x20001003;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[13] == 0x20001000 && chip.cpu.registers[15] == 0x104 && chip.cpu.carry);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[13] == 0x20001000 && chip.cpu.registers[15] == 0x104);
    chip.cpu.registers[15] = 0x108;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[13] == 0x20001000 && chip.cpu.registers[15] == 0x108);
    original_sp = chip.cpu.registers[13];
    chip.cpu.registers[15] = RP2040_BOOTROM_SIZE - 2;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_BOOTROM_SIZE && chip.cpu.registers[13] == original_sp);
    CHECK(chip.cpu.registers[15] == RP2040_BOOTROM_SIZE - 2);
    return 0;
}

static int test_load_store_and_flags(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0x4807); /* LDR r0, [pc, #28] */
    put16(0x102, 0x6801); /* LDR r1, [r0] */
    put16(0x104, 0x3101); /* ADDS r1, #1 */
    put16(0x106, 0x6001); /* STR r1, [r0] */
    put16(0x108, 0x3902); /* SUBS r1, #2 */
    put16(0x10a, 0x29ff); /* CMP r1, #255 */
    put32(0x120, RP2040_SRAM_BASE);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == RP2040_SRAM_BASE);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_MAX);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0);
    CHECK(chip.cpu.zero && chip.cpu.carry && !chip.cpu.negative && !chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_MAX - 1);
    CHECK(chip.cpu.negative && !chip.cpu.carry && !chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_MAX - 1);
    CHECK(chip.cpu.carry && chip.cpu.negative && !chip.cpu.zero);

    put16(0x100, 0x3001); /* ADDS r0, #1 */
    put16(0x102, 0x3801); /* SUBS r0, #1 */
    put16(0x104, 0x2100); /* MOVS r1, #0 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x7fffffff;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x80000000u);
    CHECK(chip.cpu.negative && chip.cpu.overflow && !chip.cpu.carry);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x7fffffffu);
    CHECK(!chip.cpu.negative && chip.cpu.overflow && chip.cpu.carry);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.zero);
    CHECK(chip.cpu.overflow && chip.cpu.carry);
    return 0;
}

static int test_subtract_with_carry(void)
{
    static const struct {
        uint32_t left, right, result;
        bool carry_in, negative, zero, carry, overflow;
    } cases[] = {
        {0, 0, 0, true, false, true, true, false},
        {0, 0, UINT32_MAX, false, true, false, false, false},
        {0, UINT32_MAX, 0, false, false, true, false, false},
        {0x80000000, 0, 0x7fffffff, false, false, false, true, true},
        {0x7fffffff, UINT32_MAX, 0x80000000, true, true, false, false, true},
        {0, 0x7fffffff, 0x80000000, false, true, false, false, false},
        {UINT32_MAX, UINT32_MAX, 0, true, false, true, true, false},
    };
    unsigned i;
    new_rom();
    put16(0x100, 0x4198); /* SBCS r0, r3 */
    put16(0x102, 0x4180); /* SBCS r0, r0 */
    put16(0x104, 0x1a43); /* SUBS r3, r0, r1 */
    put16(0x106, 0x1a00); /* SUBS r0, r0, r0 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[0] = cases[i].left;
        chip.cpu.registers[3] = cases[i].right;
        chip.cpu.carry = cases[i].carry_in;
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == cases[i].result);
        CHECK(chip.cpu.negative == cases[i].negative && chip.cpu.zero == cases[i].zero);
        CHECK(chip.cpu.carry == cases[i].carry && chip.cpu.overflow == cases[i].overflow);
        CHECK(chip.cpu.registers[3] == cases[i].right && chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[0] = 0x12345678;
    chip.cpu.carry = false;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == UINT32_MAX);
    CHECK(chip.cpu.negative && !chip.cpu.zero && !chip.cpu.carry && !chip.cpu.overflow);
    chip.cpu.registers[0] = 0x80000000;
    chip.cpu.registers[1] = 1;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x7fffffff);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[0] == 0x80000000 && chip.cpu.registers[1] == 1);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && !chip.cpu.overflow);
    return 0;
}

static int test_add_with_carry(void)
{
    static const struct {
        uint32_t left, right, result;
        bool carry_in, negative, zero, carry, overflow;
    } cases[] = {
        {0, 0, 0, false, false, true, false, false},
        {UINT32_MAX, 0, 0, true, false, true, true, false},
        {UINT32_MAX, UINT32_MAX, UINT32_MAX, true, true, false, true, false},
        {0x7fffffff, 0, 0x80000000, true, true, false, false, true},
        {0x80000000, 0x80000000, 0, false, false, true, true, true},
        {0x7fffffff, UINT32_MAX, 0x7fffffff, true, false, false, true, false}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x4169); /* ADCS r1, r5 */
    put16(0x102, 0x4149); /* ADCS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[1] = cases[i].left;
        chip.cpu.registers[5] = cases[i].right;
        chip.cpu.carry = cases[i].carry_in;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[1] == cases[i].result && chip.cpu.registers[5] == cases[i].right);
        CHECK(chip.cpu.negative == cases[i].negative && chip.cpu.zero == cases[i].zero);
        CHECK(chip.cpu.carry == cases[i].carry && chip.cpu.overflow == cases[i].overflow);
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = 0x80000000;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 1);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_multiply(void)
{
    static const struct {
        uint32_t left, right, result;
        bool carry, overflow;
    } cases[] = {
        {5, 1000000, 5000000, false, false},
        {0, UINT32_MAX, 0, true, true},
        {UINT32_MAX, 1000000, (uint32_t)-1000000, true, false},
        {UINT32_C(0x80000000), 2, 0, false, true},
        {UINT32_C(0x9e3779b9), UINT32_C(0x144cbc89), 1, true, true}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x4357); /* MULS r7, r2 */
    put16(0x102, 0x4349); /* MULS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[7] = cases[i].left;
        chip.cpu.registers[2] = cases[i].right;
        chip.cpu.carry = cases[i].carry;
        chip.cpu.overflow = cases[i].overflow;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[7] == cases[i].result && chip.cpu.registers[2] == cases[i].right);
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.carry == cases[i].carry && chip.cpu.overflow == cases[i].overflow);
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = UINT32_MAX;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 1);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[15] == 0x104);
    return 0;
}

static int test_register_lsl(void)
{
    static const struct {
        uint32_t value, shift, result;
        bool carry_in, carry_out;
    } cases[] = {
        {0x80000001, 0, 0x80000001, true, true},
        {0x80000001, 1, 2, false, true},
        {3, 31, 0x80000000, false, true},
        {1, 32, 0, false, true},
        {1, 33, 0, true, false},
        {UINT32_MAX, 255, 0, true, false},
        {7, 256, 7, false, false}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x40bb); /* LSLS r3, r7 */
    put16(0x102, 0x4089); /* LSLS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[3] = cases[i].value;
        chip.cpu.registers[7] = cases[i].shift;
        chip.cpu.carry = cases[i].carry_in;
        chip.cpu.overflow = true;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[3] == cases[i].result && chip.cpu.registers[7] == cases[i].shift);
        CHECK(chip.cpu.carry == cases[i].carry_out && chip.cpu.overflow);
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = 3;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 24);
    return 0;
}

static int test_register_lsr(void)
{
    static const struct {
        uint32_t value, shift, result;
        bool carry_in, carry_out;
    } cases[] = {
        {0x80000001, 0, 0x80000001, true, true},
        {0x80000001, 1, 0x40000000, false, true},
        {0xc0000000, 31, 1, false, true},
        {0x80000000, 32, 0, false, true},
        {0x80000000, 33, 0, true, false},
        {UINT32_MAX, 255, 0, true, false},
        {7, 256, 7, false, false}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x40fe); /* LSRS r6, r7 */
    put16(0x102, 0x40c9); /* LSRS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[6] = cases[i].value;
        chip.cpu.registers[7] = cases[i].shift;
        chip.cpu.carry = cases[i].carry_in;
        chip.cpu.overflow = true;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[6] == cases[i].result && chip.cpu.registers[7] == cases[i].shift);
        CHECK(chip.cpu.carry == cases[i].carry_out && chip.cpu.overflow);
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = 3;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0);
    return 0;
}

static int test_register_asr(void)
{
    static const struct {
        uint32_t value, shift, result;
        bool carry_in, carry_out;
    } cases[] = {
        {0x80000001, 0, 0x80000001, true, true},
        {0x80000001, 1, 0xc0000000, false, true},
        {0x80000000, 31, UINT32_MAX, true, false},
        {0x80000000, 32, UINT32_MAX, false, true},
        {0x80000000, 255, UINT32_MAX, false, true},
        {0x7fffffff, 32, 0, true, false},
        {7, 256, 7, false, false}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x413e); /* ASRS r6, r7 */
    put16(0x102, 0x4109); /* ASRS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[6] = cases[i].value;
        chip.cpu.registers[7] = cases[i].shift;
        chip.cpu.carry = cases[i].carry_in;
        chip.cpu.overflow = true;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[6] == cases[i].result && chip.cpu.registers[7] == cases[i].shift);
        CHECK(chip.cpu.carry == cases[i].carry_out && chip.cpu.overflow);
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = 3;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0);
    return 0;
}

static int test_register_ror(void)
{
    static const struct {
        uint32_t value, shift, result;
        bool carry_in, carry_out;
    } cases[] = {
        {0x80000001, 0, 0x80000001, false, false},
        {0x80000001, 1, 0xc0000000, false, true},
        {0x80000001, 31, 3, true, false},
        {0x80000001, 32, 0x80000001, false, true},
        {0x80000001, 33, 0xc0000000, false, true},
        {0x80000001, 255, 3, true, false},
        {0, 256, 0, true, true}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x41fe); /* RORS r6, r7 */
    put16(0x102, 0x41c9); /* RORS r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[6] = cases[i].value;
        chip.cpu.registers[7] = cases[i].shift;
        chip.cpu.carry = cases[i].carry_in;
        chip.cpu.overflow = true;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[6] == cases[i].result && chip.cpu.registers[7] == cases[i].shift);
        CHECK(chip.cpu.carry == cases[i].carry_out && chip.cpu.overflow);
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    chip.cpu.registers[1] = 3;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_C(0x60000000));
    return 0;
}

static int test_unsigned_extend_halfword(void)
{
    new_rom();
    put16(0x100, 0xb293); /* UXTH r3, r2 */
    put16(0x102, 0xb289); /* UXTH r1, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[2] = UINT32_C(0xdead8001);
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x8001);
    CHECK(chip.cpu.registers[2] == UINT32_C(0xdead8001));
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[1] = UINT32_C(0xffff0000);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[15] == 0x104);
    return 0;
}

static int test_signed_extend(void)
{
    new_rom();
    put16(0x100, 0xb253); /* SXTB r3, r2 */
    put16(0x102, 0xb209); /* SXTH r1, r1 */
    put16(0x104, 0xb253);
    put16(0x106, 0xb209);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    chip.cpu.registers[2] = UINT32_C(0x12345680);
    chip.cpu.registers[1] = UINT32_C(0x12348000);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == UINT32_C(0xffffff80));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_C(0xffff8000));
    chip.cpu.registers[2] = UINT32_C(0xffff007f);
    chip.cpu.registers[1] = UINT32_C(0xffff7fff);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x7f);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x7fff);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[15] == 0x108);
    return 0;
}

static int test_high_register_compare(void)
{
    new_rom();
    put16(0x100, 0x459c); /* CMP r12, r3 */
    put16(0x102, 0x4541); /* CMP r1, r8 */
    put16(0x104, 0x4501); /* Both registers low: unpredictable */
    put16(0x106, 0x4579); /* PC operand: unpredictable */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[12] = UINT32_C(0x80000000);
    chip.cpu.registers[3] = 1;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[12] == UINT32_C(0x80000000) && chip.cpu.registers[3] == 1);
    chip.cpu.registers[1] = 7;
    chip.cpu.registers[8] = 7;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && !chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[15] == 0x104);
    chip.cpu.registers[15] = 0x106;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[15] == 0x106);
    return 0;
}

static int test_cpu_events(void)
{
    new_rom();
    put16(0x100, 0xbf40); /* SEV */
    put16(0x102, 0xbf20); /* WFE consumes event */
    put16(0x104, 0xbf20); /* WFE sleeps */
    put16(0x106, 0x2107); /* MOVS r1, #7 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_send_event(NULL) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.event_pending);
    CHECK(rp2040_step(&chip) == RP2040_OK && !chip.cpu.event_pending && !chip.cpu.waiting_for_event);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.waiting_for_event && chip.cpu.registers[15] == 0x106);
    CHECK(rp2040_step(&chip) == RP2040_WAITING_EVENT && chip.cpu.registers[15] == 0x106);
    CHECK(rp2040_send_event(&chip) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 7 &&
          !chip.cpu.event_pending && !chip.cpu.waiting_for_event);
    CHECK(rp2040_send_event(&chip) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK && !chip.cpu.event_pending && !chip.cpu.waiting_for_event);
    chip.cpu.registers[15] = 0x104;
    CHECK(rp2040_step(&chip) == RP2040_INPUT_UNAVAILABLE && chip.cpu.registers[15] == 0x104);
    return 0;
}

static int test_branches_and_faults(void)
{
    static const struct {
        bool n, z, c, v;
        bool expected[14];
    } cases[] = {
        {false, false, false, false, {0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0}},
        {true,  false, true,  false, {0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1}},
        {true,  true,  true,  true,  {1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1}},
        {false, false, true,  true,  {0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1}}
    };
    size_t i;
    unsigned cond;
    new_rom();
    put16(0x100, 0x2000); /* MOVS r0, #0 */
    put16(0x102, 0xd100); /* BNE 0x106, not taken */
    put16(0x104, 0xd000); /* BEQ 0x108, taken */
    put16(0x108, 0xe7fe); /* B 0x108 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x104);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x108);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x108);

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        for (cond = 0; cond < 14; ++cond) {
            uint16_t opcode = (uint16_t)(0xd080u | (cond << 8));
            chip.bootrom[0x100] = (uint8_t)opcode;
            chip.bootrom[0x101] = (uint8_t)(opcode >> 8);
            chip.cpu.registers[15] = 0x100;
            chip.cpu.negative = cases[i].n;
            chip.cpu.zero = cases[i].z;
            chip.cpu.carry = cases[i].c;
            chip.cpu.overflow = cases[i].v;
            CHECK(rp2040_step(&chip) == RP2040_OK);
            CHECK(chip.cpu.registers[15] == (cases[i].expected[cond] ? 4u : 0x102u));
        }
    }

    chip.cpu.registers[15] = 0x200;
    chip.bootrom[0x200] = 0x00;
    chip.bootrom[0x201] = 0xde; /* Undefined encoding is not treated as a branch. */
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x200 && chip.fault_instruction == 0xde00);
    CHECK(chip.cpu.registers[15] == 0x200);
    chip.cpu.registers[15] = RP2040_BOOTROM_SIZE - 2;
    chip.bootrom[RP2040_BOOTROM_SIZE - 2] = 0x00;
    chip.bootrom[RP2040_BOOTROM_SIZE - 1] = 0xf0;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_BOOTROM_SIZE);
    CHECK(chip.cpu.registers[15] == RP2040_BOOTROM_SIZE - 2);
    return 0;
}

static int test_high_register_moves(void)
{
    new_rom();
    put16(0x100, 0x4679); /* MOV r1, pc */
    put16(0x102, 0x4685); /* MOV sp, r0 */
    put16(0x104, 0x4687); /* MOV pc, r0 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x205;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x104);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == 0x204);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x204);
    return 0;
}

static int test_high_register_add(void)
{
    new_rom();
    put16(0x100, 0x44b6); /* ADD lr, r6 */
    put16(0x102, 0x4478); /* ADD r0, pc */
    put16(0x104, 0x4485); /* ADD sp, r0 */
    put16(0x106, 0x448f); /* ADD pc, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[14] = UINT32_MAX;
    chip.cpu.registers[6] = 2;
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[14] == 1);
    CHECK(chip.cpu.registers[6] == 2 && chip.cpu.registers[15] == 0x102);
    chip.cpu.registers[0] = 1;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x107);
    chip.cpu.registers[13] = RP2040_SRAM_BASE;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == RP2040_SRAM_BASE + 0x104);
    chip.cpu.registers[1] = 7;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x110);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_immediate_shifts(void)
{
    static const struct {
        uint16_t operation;
        unsigned shift;
        uint32_t input;
        bool initial_carry;
        uint32_t result;
        bool carry;
    } cases[] = {
        {0x0000, 0,  0x80000001, true,  0x80000001, true},
        {0x0000, 0,  0,          false, 0,          false},
        {0x0000, 1,  0x80000000, false, 0,          true},
        {0x0000, 31, 3,          false, 0x80000000, true},
        {0x0800, 0,  0x80000000, false, 0,          true},
        {0x0800, 0,  0x7fffffff, true,  0,          false},
        {0x0800, 1,  1,          false, 0,          true},
        {0x0800, 31, 0x80000000, true,  1,          false},
        {0x1000, 0,  0x80000000, false, UINT32_MAX, true},
        {0x1000, 0,  0x7fffffff, true,  0,          false},
        {0x1000, 1,  0x80000001, false, 0xc0000000, true},
        {0x1000, 31, 0x80000000, true,  UINT32_MAX, false}
    };
    size_t i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        uint16_t opcode = (uint16_t)(cases[i].operation | (cases[i].shift << 6) | (1u << 3));
        chip.bootrom[0x100] = (uint8_t)opcode;
        chip.bootrom[0x101] = (uint8_t)(opcode >> 8);
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[1] = cases[i].input;
        chip.cpu.carry = cases[i].initial_carry;
        chip.cpu.overflow = true;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[0] == cases[i].result);
        CHECK(chip.cpu.carry == cases[i].carry && chip.cpu.overflow);
        CHECK(chip.cpu.zero == (cases[i].result == 0));
        CHECK(chip.cpu.negative == ((cases[i].result >> 31) != 0));
        CHECK(chip.cpu.registers[15] == 0x102);
    }
    return 0;
}

static int test_peripheral_registers(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa0, &value) == RP2040_OK);
    CHECK(value == UINT32_MAX);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK);
    CHECK(value == 0x7fff);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa8, &value) == RP2040_OK);
    CHECK(value == UINT32_MAX);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xac, &value) == RP2040_OK);
    CHECK(value == 0x7fff);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_VREG_BASE + 8, &value) == RP2040_OK && value == 0);

    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa0, 0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa0, &value) == RP2040_OK && value == 0x12345678);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 0x7fff);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x1000 + 0xa4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2000 + 0xa4, 0xffff0002) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3000 + 0xa4, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xac, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xac, &value) == RP2040_OK && value == 0x7fff);
    CHECK(rp2040_write32(&chip, RP2040_SYSCFG_BASE + 4, 0x12345678) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SYSCFG_BASE + 0x2000, 0x80000001) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE, &value) == RP2040_OK && value == 0x80000001);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE + 4, &value) == RP2040_OK && value == 0x12345678);
    chip.peripherals.chip_reset_status = 0x01110100;
    CHECK(rp2040_write32(&chip, RP2040_VREG_BASE + 8, 0x00110100) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_VREG_BASE + 8, &value) == RP2040_OK && value == 0x01110100);
    CHECK(rp2040_write32(&chip, RP2040_VREG_BASE + 8, 0x01000000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_VREG_BASE + 8, &value) == RP2040_OK && value == 0x00110100);
    CHECK(rp2040_write32(&chip, RP2040_VREG_BASE + 0x2008, 0x01000000) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xb0, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xb0, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x1000 + 0xa0, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2000 + 0xb0, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x4000 + 0xa0, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa1, 0) == RP2040_UNALIGNED_ACCESS);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa0, &value) == RP2040_OK && value == UINT32_MAX);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 0x7fff);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa8, &value) == RP2040_OK && value == UINT32_MAX);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_VREG_BASE + 8, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_branch_exchange(void)
{
    new_rom();
    put16(0x100, 0x4770); /* BX lr */
    put16(0x102, 0x4788); /* BLX r1 */
    put16(0x104, 0x47f0); /* BLX lr */
    put16(0x106, 0x47f8); /* BLX pc is unsupported. */
    put16(0x108, 0x4789); /* Invalid low encoding bits. */
    put16(0x204, 0x4770); /* BX lr */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[14] = 0x205;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x204);
    CHECK(chip.cpu.carry);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[14] = 0x204;
    CHECK(rp2040_step(&chip) == RP2040_INVALID_BRANCH_TARGET);
    CHECK(chip.fault_address == 0x204 && chip.cpu.registers[15] == 0x100);
    chip.bootrom[0x100] = 0x78; /* BX pc is not implemented. */
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x100 && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[1] = 0x205;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x204);
    CHECK(chip.cpu.registers[14] == 0x105 && chip.cpu.carry);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x104);
    chip.cpu.registers[14] = 0x301;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x300);
    CHECK(chip.cpu.registers[14] == 0x107);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[1] = 0x200;
    CHECK(rp2040_step(&chip) == RP2040_INVALID_BRANCH_TARGET);
    CHECK(chip.fault_address == 0x200 && chip.cpu.registers[15] == 0x102 && chip.cpu.registers[14] == 0x107);
    chip.cpu.registers[15] = 0x106;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[14] == 0x107);
    chip.cpu.registers[15] = 0x108;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[14] == 0x107);
    return 0;
}

static int test_reset_controller_and_pads(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE, &value) == RP2040_OK && value == 0x01ffffff);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 4, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 8, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_set_reset_done_inputs(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_reset_done_inputs(&chip, 0x02000000) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, 0x101) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(chip.fault_address == RP2040_RESETS_BASE + 8);
    CHECK(rp2040_set_reset_done_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_set_reset_done_inputs(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x101);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE, &value) == RP2040_OK && value == 0x01ffffff);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PADS_BANK0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE, &value) == RP2040_OK && value == 0x01fffeff);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0x56);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 0x78, &value) == RP2040_OK && value == 0x56);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 0x7c, &value) == RP2040_OK && value == 0xda);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 0x80, &value) == RP2040_OK && value == 0x5a);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 0x84, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 0x3004, 0x40) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0xbf);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 0x2004, 0x40) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 0x1004, 0xff) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PADS_BANK0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x1000, RP2040_RESET_PADS_BANK0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0x56);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 4, 0x12) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SYSCFG) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE, 0x01fffffe) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0x12);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 0x1004, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE, UINT32_C(0xfffffeff)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 4, &value) == RP2040_OK && value == 0x56);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE, &value) == RP2040_OK && value == 0x01ffffff);
    return 0;
}

static int test_bit_clear(void)
{
    new_rom();
    put16(0x100, 0x4388); /* BICS r0, r1 */
    put16(0x102, 0x4380); /* BICS r0, r0 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0xff00ff00;
    chip.cpu.registers[1] = 0x0f0f0f0f;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0xf000f000);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_qspi_registers_and_timer(void)
{
    const uint32_t resets = RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI | RP2040_RESET_TIMER;
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_advance_time(NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_TBMAN_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_TBMAN_BASE, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 4, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x20, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x20, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x38, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 4, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_advance_time(&chip, 100) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, resets) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == resets);
    for (i = 0; i < 6; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4 + 8 * i, &value) == RP2040_OK && value == 0x1f);
    }
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4, &value) == RP2040_OK && value == 0x3003331f);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x3004, 0x30000000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4, &value) == RP2040_OK && value == 0x3331f);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 4, &value) == RP2040_OK && value == 0x56);
    for (i = 2; i <= 5; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 4 * i, &value) == RP2040_OK && value == 0x52);
    }
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 0x18, &value) == RP2040_OK && value == 0x5a);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x1008, 0xff) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 8, &value) == RP2040_OK && value == 0xad);

    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x0c, &value) == RP2040_OK && value == UINT32_MAX);
    CHECK(rp2040_advance_time(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x24, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x0c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 8, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x2030, 1) == RP2040_OK);
    CHECK(rp2040_advance_time(&chip, 42) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3030, 1) == RP2040_OK);
    CHECK(rp2040_advance_time(&chip, 42) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 42);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 4, 7) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 42);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x10, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x10, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x20, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x20, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x38, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3038, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x38, &value) == RP2040_OK && value == 13);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x2038, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4, &value) == RP2040_OK && value == 0x3331f);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 42);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 8, &value) == RP2040_OK && value == 0x52);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, resets) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, resets) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 4, &value) == RP2040_OK && value == 0x1f);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE + 8, &value) == RP2040_OK && value == 0x52);
    CHECK(rp2040_read32(&chip, RP2040_PADS_QSPI_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x38, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_timer_alarms(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0xbf00);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 4, UINT32_MAX - 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x10, UINT32_MAX - 2) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x14, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x20, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISER, 1) == RP2040_OK);
    CHECK(rp2040_advance_time(&chip, 3) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x20, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_advance_time(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x34, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x40, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_EXCEPTION);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x34, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 1) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3c, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x40, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 2) == RP2040_OK);
    CHECK(rp2040_advance_time(&chip, UINT64_C(0x100000001)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x28, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_TIMER_BASE + 0x34, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_NVIC_ISPR, &value) == RP2040_OK && value == 2);
    return 0;
}

static int test_tst_register(void)
{
    new_rom();
    put16(0x100, 0x4208); /* TST r0, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x80000001;
    chip.cpu.registers[1] = 0x80000000;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(chip.cpu.registers[0] == 0x80000001 && chip.cpu.registers[1] == 0x80000000);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[1] = 2;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_qspi_inputs(void)
{
    const uint32_t resets = RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI;
    uint32_t value = 0xabcdef01;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x40) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, resets) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(chip.fault_address == RP2040_SIO_BASE + 8 && value == 0xabcdef01);
    for (i = 1; i <= 6; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x3000 + 4 * i, 0x40) == RP2040_OK);
    }
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x3001f) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x1f) == RP2040_OK);
    for (i = 1; i <= 6; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x2000 + 4 * i, 0x40) == RP2040_OK);
    }
    CHECK(rp2040_set_qspi_inputs(&chip, 0x2a) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x2a);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x300c, 0x40) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x22);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x200c, 0x40) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x1001f) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x28);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 4, 0x3001f) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x29);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x3018, 0x40) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x2b);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x2001f) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x29);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3f) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x80) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, resets) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_OK && value == 0x3f);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 8, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, resets) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 8, &value) == RP2040_INPUT_UNAVAILABLE);
    return 0;
}

static int test_stack_pointer_adjustment(void)
{
    new_rom();
    put16(0x100, 0xb085); /* SUB sp, #20 */
    put16(0x102, 0xb005); /* ADD sp, #20 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x100;
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == RP2040_SRAM_BASE + 0xec);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == RP2040_SRAM_BASE + 0x100);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_bit_and(void)
{
    new_rom();
    put16(0x100, 0x4008); /* ANDS r0, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x80000001;
    chip.cpu.registers[1] = 0x80000000;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x80000000);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[1] = 1;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    return 0;
}

static int test_negate_and_address(void)
{
    static const struct {
        uint32_t input, result;
        bool negative, zero, carry, overflow;
    } cases[] = {
        {0, 0, false, true, true, false},
        {1, UINT32_MAX, true, false, false, false},
        {UINT32_C(0x80000000), UINT32_C(0x80000000), true, false, false, true},
        {UINT32_MAX, 1, false, false, false, false}
    };
    size_t i;
    new_rom();
    put16(0x100, 0x4248); /* NEGS r0, r1 */
    put16(0x102, 0xa203); /* ADR r2, pc + 12 */
    put16(0x104, 0xab05); /* ADD r3, sp, #20 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        chip.cpu.registers[15] = 0x100;
        chip.cpu.registers[1] = cases[i].input;
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[0] == cases[i].result && chip.cpu.registers[1] == cases[i].input);
        CHECK(chip.cpu.negative == cases[i].negative && chip.cpu.zero == cases[i].zero);
        CHECK(chip.cpu.carry == cases[i].carry && chip.cpu.overflow == cases[i].overflow);
    }
    chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x100;
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0x110);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == RP2040_SRAM_BASE + 0x114);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[1] = 0x80000000;
    chip.bootrom[0x100] = 0x49; /* NEGS r1, r1 */
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x80000000);
    CHECK(chip.cpu.overflow && chip.cpu.negative && !chip.cpu.carry);
    return 0;
}

static int test_halfword_transfers(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0x8041); /* STRH r1, [r0, #2] */
    put16(0x102, 0x8842); /* LDRH r2, [r0, #2] */
    put32(0x120, 0x89abcdef);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, 0xabcdef98) == RP2040_OK);
    chip.cpu.registers[0] = RP2040_SRAM_BASE;
    chip.cpu.registers[1] = 0x12345678;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE, &value) == RP2040_OK && value == 0x5678ef98);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0x5678);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[0] = 0x11e;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0xcdef);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[0] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0x5678);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[0] = RP2040_SRAM_BASE + 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + 3 && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[0] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 2;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[0] = RP2040_CLOCKS_BASE - 2;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    chip.cpu.registers[15] = 0x102;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_CLOCKS_BASE && chip.cpu.registers[15] == 0x102);
    return 0;
}

static int test_store_register_offset(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0x5099); /* STR r1, [r3, r2] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[1] = 0x12345678;
    chip.cpu.registers[2] = 4;
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 4, &value) == RP2040_OK && value == 0x12345678);
    CHECK(chip.cpu.negative && chip.cpu.carry);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[2] = 3;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + 3 && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[2] = RP2040_SRAM_SIZE;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x100);
    return 0;
}

static int test_load_register_offset(void)
{
    new_rom();
    put16(0x100, 0x5899); /* LDR r1, [r3, r2] */
    put16(0x102, 0x589b); /* LDR r3, [r3, r2] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 4, 0x12345678) == RP2040_OK);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.registers[2] = 4;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x12345678);
    CHECK(chip.cpu.registers[3] == RP2040_SRAM_BASE && chip.cpu.registers[2] == 4);
    CHECK(chip.cpu.negative && chip.cpu.carry && !chip.cpu.zero && !chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x12345678);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.registers[2] = 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.cpu.registers[1] == 0x12345678 && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[3] = UINT32_MAX - 3;
    chip.cpu.registers[2] = RP2040_SRAM_BASE + 8;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x12345678);
    return 0;
}

static int test_register_offset_halfword_and_signed_loads(void)
{
    new_rom();
    put16(0x100, 0x5299); /* STRH r1, [r3, r2] */
    put16(0x102, 0x5a99); /* LDRH r1, [r3, r2] */
    put16(0x104, 0x5699); /* LDRSB r1, [r3, r2] */
    put16(0x106, 0x5e99); /* LDRSH r1, [r3, r2] */
    put16(0x108, 0x5a9b); /* LDRH r3, [r3, r2] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[1] = UINT32_C(0x12348080);
    chip.cpu.registers[2] = 2;
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.negative = chip.cpu.zero = chip.cpu.carry = chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.sram[2] == 0x80 && chip.sram[3] == 0x80);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x8080);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_C(0xffffff80));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == UINT32_C(0xffff8080));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x8080);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.registers[2] = 1;
    chip.sram[1] = 0x7f;
    chip.cpu.registers[15] = 0x104;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x7f);
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + 1 && chip.cpu.registers[15] == 0x106);
    CHECK(chip.cpu.registers[1] == 0x7f);
    chip.cpu.registers[2] = 2;
    chip.sram[2] = 0xff;
    chip.sram[3] = 0x7f;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x7fff);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[2] = 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[15] = 0x106;
    chip.cpu.registers[2] = RP2040_SRAM_SIZE;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ && chip.cpu.registers[1] == 0x7fff);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x106);
    return 0;
}

static int test_xip_control(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 4, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE + 8, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 10);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 0x2000, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 10);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 0x3000, 8) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 0x2000, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 0x1000, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE + 0x2000, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_XIP_CTRL_BASE + 0x2004, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE + 0x14, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_CTRL_BASE, &value) == RP2040_OK && value == 3);
    return 0;
}

static int test_ssi_registers(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 6);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x48, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf0, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf4, &value) == RP2040_OK && value == 0x03000000);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf0, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE, &value) == RP2040_OK && value == 0x017fffff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 4, &value) == RP2040_OK && value == 0xffff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x14, &value) == RP2040_OK && value == 0xffff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf0, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf4, &value) == RP2040_OK && value == 0xff07fb3f);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x10, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 4, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf0, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE, &value) == RP2040_OK && value == 0x017fffff);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 3) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(chip.fault_address == RP2040_XIP_SSI_BASE + 0x60);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 6);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x28, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x18, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x1008, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x10, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x14, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf0, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf4, &value) == RP2040_OK && value == 0x03000000);
    return 0;
}

static int test_ssi_deselected_transfers(void)
{
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 6) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x12) == RP2040_INPUT_UNAVAILABLE);
    CHECK(chip.fault_address == RP2040_XIP_SSI_BASE + 0x60);
    for (i = 0; i < 16; ++i) {
        CHECK(rp2040_set_qspi_inputs(&chip, (i & 1u) ? 8 : 0) == RP2040_OK);
        CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, i) == RP2040_OK);
    }
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 16);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 0x1e);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK);
        CHECK(value == ((i & 1u) ? 0xffu : 0u));
    }
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    for (i = 8; i < 16; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK);
        CHECK(value == ((i & 1u) ? 0xffu : 0u));
    }
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x2300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0x20000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70100) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    return 0;
}

static int flash_exchange(uint8_t output, uint8_t expected)
{
    uint32_t value;
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, output) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK);
    CHECK(value == expected);
    return 0;
}

static int test_byte_transfers_immediate(void)
{
    new_rom();
    put16(0x100, 0x78d1); /* LDRB r1, [r2, #3] */
    put16(0x102, 0x70d1); /* STRB r1, [r2, #3] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[2] = RP2040_SRAM_BASE;
    chip.sram[3] = 0xfe;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[1] == 0xfe && chip.cpu.carry);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[2] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 3;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    CHECK(chip.cpu.registers[15] == 0x100 && chip.cpu.registers[1] == 0xfe);
    chip.cpu.registers[15] = 0x102;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x102);
    chip.cpu.registers[2] = RP2040_SRAM_BASE;
    chip.cpu.registers[1] = 0x1234abcd;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.sram[3] == 0xcd);
    CHECK(chip.cpu.carry);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[2] = 0xffd;
    chip.bootrom[0x1000] = 0xa5;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0xa5);
    return 0;
}

static int test_byte_transfers_register(void)
{
    new_rom();
    put16(0x100, 0x5499); /* STRB r1, [r3, r2] */
    put16(0x102, 0x5c99); /* LDRB r1, [r3, r2] */
    put16(0x104, 0x5c9b); /* LDRB r3, [r3, r2] */
    put16(0x106, 0x5c9a); /* LDRB r2, [r3, r2] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[1] = 0x123456ab;
    chip.cpu.registers[2] = 3;
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.negative = true;
    chip.cpu.zero = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.sram[3] == 0xab);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0xab);
    CHECK(chip.cpu.registers[2] == 3 && chip.cpu.registers[3] == RP2040_SRAM_BASE);
    CHECK(chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0xab);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0xab);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[2] = RP2040_SRAM_SIZE;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    CHECK(chip.cpu.registers[1] == 0xab && chip.cpu.registers[15] == 0x102);
    chip.cpu.registers[15] = 0x100;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[3] = UINT32_MAX;
    chip.cpu.registers[2] = RP2040_SRAM_BASE + 4;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0xab);
    return 0;
}

static int test_unsigned_extend_byte(void)
{
    new_rom();
    put16(0x100, 0xb2e2); /* UXTB r2, r4 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[4] = 0x123456ab;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[2] == 0xab);
    CHECK(chip.cpu.negative && chip.cpu.carry && !chip.cpu.zero && !chip.cpu.overflow);
    return 0;
}

static int test_reverse_bytes(void)
{
    new_rom();
    put16(0x100, 0xba13); /* REV r3, r2 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[2] = 0x1234abcd;
    chip.cpu.zero = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[3] == 0xcdab3412);
    CHECK(chip.cpu.zero && chip.cpu.overflow && !chip.cpu.negative && !chip.cpu.carry);
    return 0;
}

static int test_missing_thumb_opcodes(void)
{
    uint32_t original_sp;
    new_rom();
    put16(0x100, 0x42c8); /* CMN r0, r1 */
    put16(0x102, 0xba4b); /* REV16 r3, r1 */
    put16(0x104, 0xbad3); /* REVSH r3, r2 */
    put16(0x106, 0xbf10); /* YIELD */
    put16(0x108, 0xdf7f); /* SVC #127 */
    put32(4 * 11, 0x221);
    put16(0x220, 0x4770); /* BX lr */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    original_sp = chip.cpu.registers[13];
    chip.cpu.registers[0] = UINT32_MAX;
    chip.cpu.registers[1] = 1;
    chip.cpu.registers[2] = 0x123480fe;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.zero && chip.cpu.carry && !chip.cpu.negative && !chip.cpu.overflow);
    chip.cpu.registers[1] = 0x1234abcd;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x3412cdab);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0xfffffe80);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x108);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 11 &&
          chip.cpu.registers[15] == 0x220 &&
          chip.cpu.registers[13] == ((original_sp - 32u) & ~UINT32_C(7)));
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 0 &&
          chip.cpu.registers[15] == 0x10a && chip.cpu.registers[13] == original_sp);
    return 0;
}

static int test_ssi_flash_read(void)
{
    static const uint8_t id[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef};
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_attach_flash(NULL, flash_image, sizeof(flash_image)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_attach_flash(&chip, NULL, sizeof(flash_image)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image) - 1) == RP2040_INVALID_ARGUMENT);
    flash_image[0x1234] = 0x69;
    flash_image[0x1235] = 0x96;
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x04, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x14, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 6) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_set_flash_status1(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_status1(&chip, 3) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x05) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_flash_status1(&chip, 0x80) == RP2040_OK);
    CHECK(flash_exchange(0x05, 0xff) == 0);
    CHECK(flash_exchange(0, 0x80) == 0);
    CHECK(rp2040_set_flash_status1(&chip, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0 && !chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x05, 0xff) == 0);
    CHECK(flash_exchange(0, 0x82) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x04, 0xff) == 0 && chip.flash.write_enabled);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x04, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(!chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_set_flash_unique_id(NULL, id) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_unique_id(&chip, NULL) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x4b) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_flash_unique_id(&chip, id) == RP2040_OK);
    CHECK(flash_exchange(0x4b, 0xff) == 0);
    CHECK(rp2040_set_flash_unique_id(&chip, id) == RP2040_UNSUPPORTED_PERIPHERAL);
    for (i = 0; i < 4; ++i) CHECK(flash_exchange(0, 0xff) == 0);
    for (i = 0; i < sizeof(id); ++i) CHECK(flash_exchange(0, id[i]) == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x35) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_flash_status2(&chip, 0x02) == RP2040_OK);
    CHECK(flash_exchange(0x35, 0xff) == 0);
    CHECK(rp2040_set_flash_status2(&chip, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(flash_exchange(0x00, 0x02) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0xff, 0xff) == 0);
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x100c, 0x100) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x100c, 0x100) == RP2040_OK);
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(flash_exchange(0x00, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0x34, 0xff) == 0);
    CHECK(flash_exchange(0, 0x69) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0x10000) == RP2040_OK);
    CHECK(flash_exchange(0, 0x69) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x9f) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x1e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x03) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 8, 0xda) == RP2040_OK);
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 8, 0x52) == RP2040_OK);
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(flash_exchange(0x20, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    flash_image[RP2040_FLASH_SIZE - 1] = 0xa5;
    CHECK(flash_exchange(0x03, 0xff) == 0);
    CHECK(flash_exchange(0x1f, 0xff) == 0);
    CHECK(flash_exchange(0xff, 0xff) == 0);
    CHECK(flash_exchange(0xff, 0xff) == 0);
    CHECK(flash_exchange(0, 0xa5) == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_reset(&chip) == RP2040_OK && chip.flash.image == flash_image &&
          chip.flash.status1_configured && chip.flash.status1 == 0x80 &&
          chip.flash.status2_configured && chip.flash.status2 == 0x02 &&
          chip.flash.unique_id_configured && memcmp(chip.flash.unique_id, id, sizeof(id)) == 0);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK &&
          !chip.flash.unique_id_configured);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK && chip.flash.image == NULL &&
          !chip.flash.unique_id_configured);
    return 0;
}

static int setup_writable_flash(void)
{
    new_rom();
    memset(flash_image, 0, sizeof(flash_image));
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_writable(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_status1(&chip, 0) == RP2040_OK);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x04, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x14, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 6) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    return 0;
}

static int test_ssi_flash_sector_erase(void)
{
    unsigned i;
    CHECK(setup_writable_flash() == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x20, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0x34, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(flash_image[0x1234] == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x20, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0x34, 0xff) == 0);
    CHECK(flash_image[0x1234] == 0 && chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(!chip.flash.write_enabled && flash_image[0xfff] == 0 && flash_image[0x2000] == 0);
    for (i = 0x1000; i < 0x2000; ++i) CHECK(flash_image[i] == 0xff);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_set_flash_status1(&chip, 4) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x20) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_flash_status1(&chip, 0) == RP2040_OK);
    CHECK(flash_exchange(0x20, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(chip.flash.write_enabled && flash_image[0] == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x20, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(chip.flash.write_enabled && flash_image[0] == 0);
    return 0;
}

static int test_ssi_flash_page_program(void)
{
    unsigned i;
    CHECK(setup_writable_flash() == 0);
    memset(flash_image + 0x1200, 0xff, 256);
    flash_image[0x12ff] = 0x3f;
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x02, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0xff, 0xff) == 0);
    CHECK(flash_exchange(0xf0, 0xff) == 0);
    CHECK(flash_exchange(0x55, 0xff) == 0);
    CHECK(flash_image[0x12ff] == 0x3f && flash_image[0x1200] == 0xff);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(flash_image[0x12ff] == 0x30 && flash_image[0x1200] == 0x55);
    CHECK(flash_image[0x1300] == 0 && !chip.flash.write_enabled);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x02, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    for (i = 0; i < 256; ++i) CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0xff, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(flash_image[0x1200] == 0x55 && flash_image[0x1201] == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x02, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(flash_image[0x1200] == 0x55);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x06, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(flash_exchange(0x02, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(flash_exchange(0x12, 0xff) == 0);
    CHECK(flash_exchange(0, 0xff) == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(chip.flash.write_enabled && flash_image[0x1200] == 0x55);
    return 0;
}

static int test_usb_endpoint_registers(void)
{
    uint32_t value;
    uint16_t halfword;
    uint8_t byte;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_DPRAM_BASE, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 1) == RP2040_PERIPHERAL_IN_RESET &&
          chip.fault_address == RP2040_USBCTRL_REGS_BASE + 0x204c);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write16(&chip, RP2040_USBCTRL_DPRAM_BASE, 0x1234) == RP2040_OK);
    CHECK(rp2040_write8(&chip, RP2040_USBCTRL_DPRAM_BASE + 2, 0x56) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write8(&chip, RP2040_USBCTRL_DPRAM_BASE + 3, 0x78) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE, &value) == RP2040_OK && value == 0x78561234);
    CHECK(rp2040_read16(&chip, RP2040_USBCTRL_DPRAM_BASE, &halfword) == RP2040_OK && halfword == 0x1234);
    CHECK(rp2040_read8(&chip, RP2040_USBCTRL_DPRAM_BASE + 3, &byte) == RP2040_OK && byte == 0x78);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_DPRAM_BASE + RP2040_USBCTRL_DPRAM_SIZE - 4,
                         0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE + RP2040_USBCTRL_DPRAM_SIZE - 4, &value) ==
          RP2040_OK && value == 0x12345678);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE + RP2040_USBCTRL_DPRAM_SIZE, &value) ==
          RP2040_UNMAPPED_READ);
    CHECK(rp2040_write8(&chip, RP2040_USBCTRL_DPRAM_BASE + RP2040_USBCTRL_DPRAM_SIZE, 1) ==
          RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write16(&chip, RP2040_USBCTRL_DPRAM_BASE + 1, 0) == RP2040_UNALIGNED_ACCESS);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x3c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE, &value) == RP2040_OK && value == 0x000f007f);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x3c, &value) == RP2040_OK && value == 0x060f007f);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 0x80000002) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, &value) == RP2040_OK &&
          value == UINT32_C(0x80000002));
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x44, 0xffff) == RP2040_OK &&
          chip.peripherals.usb_sof_wr == 0x7ff);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x44, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x48, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x48, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x4c, 0x90000000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 0x20000000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x104c, 0x10000000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x304c, 0x20000000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 0x10000) ==
          RP2040_UNSUPPORTED_PERIPHERAL && chip.fault_address == RP2040_USBCTRL_REGS_BASE + 0x204c);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x4c, 0x10000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x4c, &value) == RP2040_OK &&
          value == UINT32_C(0x80000000));
    CHECK(rp2040_set_usb_sie_status(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_usb_sie_status(&chip, 2) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_sie_status(&chip, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x78, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x78, &value) == RP2040_OK && value == 63);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, 0x80000000) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_sie_status(&chip, 0x80000401) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_OK && value == 0x401);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x54, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x54, &value) == RP2040_OK && value == 0xfffe);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x58, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x58, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x5c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x5c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x8c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x8c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x98, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x98, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x60, 0x80000003) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x60, &value) == RP2040_OK &&
          value == UINT32_C(0x80000003));
    CHECK(rp2040_set_usb_abort_done(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, 1) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_abort_done(&chip, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x60, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x64, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x68, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x68, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x6c, &value) == RP2040_OK &&
          value == UINT32_C(0x00100010));
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x6c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x6c, &value) == RP2040_OK &&
          value == UINT32_C(0x03ff03ff));
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x70, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x70, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x74, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x74, &value) == RP2040_OK && value == 15);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_phy_inputs(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_usb_phy_inputs(&chip, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_phy_inputs(&chip, 0x420000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_usb_phy_inputs(&chip, 0x420000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_OK &&
          value == UINT32_C(0x0042ff77));
    CHECK(rp2040_set_usb_sie_status(&chip, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x80, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x80, &value) == RP2040_OK && value == 0x9fff);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x84, &value) == RP2040_OK && value == 0x1f1f);
    CHECK(rp2040_set_usb_phy_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x84, 0xffffe0ff) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x84, &value) == RP2040_OK && value == 0x001f);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x90, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x94, 0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x90, &value) == RP2040_OK && value == 0xfffff);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x94, &value) == RP2040_OK && value == 0x45678);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x90, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x94, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x98, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_DPRAM_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x3c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, &value) == RP2040_OK && value == 0);
    CHECK(chip.peripherals.usb_sof_wr == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x4c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x54, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x60, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x68, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x6c, &value) == RP2040_OK &&
          value == UINT32_C(0x00100010));
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x74, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x78, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x80, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x84, &value) == RP2040_OK && value == 0x1f1f);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x90, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x94, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE, 4) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_usb_disconnected(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_usb_disconnected(NULL, true) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_USBCTRL) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 0x10000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_usb_disconnected(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 3) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 0x10000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_usb_sie_status(&chip, 1) == RP2040_OK);
    CHECK(rp2040_set_usb_phy_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x50, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x7c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x204c, 0x10000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_USBCTRL_REGS_BASE + 0x4c, &value) == RP2040_OK && value == 0x10000);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 2) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_usb_disconnected(&chip, false) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x304c, 0x10000) == RP2040_OK);
    CHECK(rp2040_set_usb_disconnected(&chip, false) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x40, 0) == RP2040_OK);
    CHECK(rp2040_set_usb_disconnected(&chip, false) == RP2040_OK);
    CHECK(rp2040_set_usb_disconnected(&chip, true) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK && chip.usb_disconnected);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK && !chip.usb_disconnected);
    return 0;
}

static int test_rtc_divider(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_rtc_active(NULL, false) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_set_rtc_calendar(NULL, 0, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_rtc_calendar(&chip, 0, 0) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_rtc_active(&chip, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_complete_rtc_load(&chip, 0, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0x10) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x10);
    CHECK(rp2040_complete_rtc_load(&chip, UINT32_MAX, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0x101) == RP2040_OK);
    CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x111);
    CHECK(rp2040_complete_rtc_load(&chip, 0x00202401, 0x01020304) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x18, &value) == RP2040_OK && value == 0x00202401);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x1c, &value) == RP2040_OK && value == 0x01020304);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x101);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0x101) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x101);
    CHECK(rp2040_set_rtc_active(&chip, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x103);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0x100) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x1c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_rtc_calendar(&chip, UINT32_C(0x01000000), 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_rtc_calendar(&chip, 0, UINT32_C(0x08000000)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_rtc_calendar(&chip, 0x00123412, 0x03112233) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x1c, &value) == RP2040_OK && value == 0x03112233);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x18, &value) == RP2040_OK && value == 0x00123412);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x1c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE, UINT32_C(0x12345678)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x2000, 0x8000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE, &value) == RP2040_OK && value == 0xd678);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 4, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 8, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 4, &value) == RP2040_OK &&
          value == UINT32_C(0x00ffff1f));
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x3008, 0x01000001) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 8, &value) == RP2040_OK &&
          value == UINT32_C(0x061f3f3e));
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_INPUT_UNAVAILABLE);
    return 0;
}

static int test_pio_instruction_memory(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PIO0_BASE + 0x48, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PIO0 | RP2040_RESET_PIO1) ==
          RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PIO0_BASE + 0x48, UINT32_C(0x1234abcd)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PIO1_BASE + 0xc4, UINT32_C(0xffff5678)) == RP2040_OK);
    CHECK(chip.peripherals.pio_instruction_valid[0][0] && chip.peripherals.pio_instruction[0][0] == 0xabcd);
    CHECK(chip.peripherals.pio_instruction_valid[1][31] && chip.peripherals.pio_instruction[1][31] == 0x5678);
    CHECK(rp2040_read32(&chip, RP2040_PIO0_BASE + 0x48, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_PIO1_BASE + 0xc8, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PIO0) == RP2040_OK);
    CHECK(!chip.peripherals.pio_instruction_valid[0][0] && chip.peripherals.pio_instruction_valid[1][31]);
    CHECK(rp2040_reset(&chip) == RP2040_OK && !chip.peripherals.pio_instruction_valid[1][31]);
    return 0;
}

static int test_gpio_control(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x7c, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_IO_BANK0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x7c, &value) == RP2040_OK && value == 0x1f);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x7c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0x307c, 0x10000001) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x7c, &value) == RP2040_OK &&
          value == UINT32_C(0x2003331e));
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x78, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 0xec, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x10, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x1c, 3) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x10, &value) == RP2040_OK &&
          value == UINT32_C(0x3ffffffb));
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x28, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x20, &value) == RP2040_OK && value == 5);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x24, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_IO_BANK0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_IO_BANK0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0x7c, &value) == RP2040_OK && value == 0x1f);
    CHECK(rp2040_read32(&chip, RP2040_IO_BANK0_BASE + 0xec, &value) == RP2040_OK && value == 0x1f);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x20, &value) == RP2040_OK && value == 5);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x10, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_gpio_inputs(&chip, UINT32_C(0x40000000)) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_gpio_inputs(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 4, 0x1001f) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_gpio_inputs(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 4, 0x3001f) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PADS_BANK0_BASE + 8, 0x16) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    return 0;
}

static int test_spi_prescaler(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 4) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SPI0 | RP2040_RESET_SPI1) ==
          RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x10, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE, &value) == RP2040_OK && value == 0xffff);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 4, 0x0d) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x2004, 2) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 4, &value) == RP2040_OK && value == 0x0d);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x10, &value) == RP2040_OK && value == 0xfe);
    CHECK(rp2040_write32(&chip, RP2040_SPI1_BASE + 0x10, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI1_BASE + 0x2010, 0x10) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI1_BASE + 0x10, &value) == RP2040_OK && value == 0x16);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_SPI1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SPI1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI1_BASE + 0x10, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x10, &value) == RP2040_OK && value == 0xfe);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 4, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_dma_addresses(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE, 0x1234) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x444, 1) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE, 0x1234) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 11 * 0x40 + 4, 0x5678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE, &value) == RP2040_OK && value == 0x1234);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 11 * 0x40 + 4, &value) == RP2040_OK && value == 0x5678);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 8, 123) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x804, &value) == RP2040_OK && value == 123);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 11 * 0x40 + 0x10, &value) == RP2040_OK && value == 11u << 11);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 0x00123451) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x20, &value) == RP2040_OK && value == 0x00123451);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x8c, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x0c, &value) == RP2040_OK && value == 0x00123451);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x50, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 3) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 8, &value) == RP2040_OK && value == 123);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x0c, &value) == RP2040_OK && value == 0x01123451);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x0c, &value) == RP2040_OK && value == 0x01000000);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x430, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x88, 9) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x8c, 1 | (2u << 11)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x88, &value) == RP2040_OK && value == 9);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0xd0, 1 | (3u << 11)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0xdc, 12) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0xc8, &value) == RP2040_OK && value == 12);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x110, 1 | (4u << 11)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x124, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x12c, 0x5678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x104, &value) == RP2040_OK && value == 0x5678);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x108, &value) == RP2040_OK && value == 7);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x150, 0x200000 | (5u << 11)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x17c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_OK && value == (1u << 5));
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x190, 1 | (6u << 11)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x1b8, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x1bc, 0x1234) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x180, &value) == RP2040_OK && value == 0x1234);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x188, &value) == RP2040_OK && value == 5);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x444, (1u << 3) | (1u << 6)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x444, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0xcc, &value) == RP2040_OK && (value & 0x01000000) == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x18c, &value) == RP2040_OK && (value & 0x01000000) == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x8c, &value) == RP2040_OK && (value & 0x01000000) != 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x188, &value) == RP2040_OK && value == 5);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_OK && value == (1u << 5));
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 1u << 6) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x18c, &value) == RP2040_OK && (value & 0x01000000) != 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 12 * 0x40, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 11 * 0x40 + 4, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x804, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x50, 1 | (1u << 11)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x5c, 1) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x444, 2) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x6c, 0x1234) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK);
    return 0;
}

static int test_dma_interrupts(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    chip.peripherals.dma_interrupt_raw = 3;
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x404, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x414, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x40c, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x41c, &value) == RP2040_OK && value == 2);
    CHECK((chip.cpu.interrupt_pending & (3u << 11)) == (3u << 11));
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x40c, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x408, 4) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x40c, &value) == RP2040_OK && value == 4);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x40c, 4) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x40c, &value) == RP2040_OK && value == 4);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x408, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x40c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x414, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_dma_spi_bytes(void)
{
    uint32_t value;
    uint16_t output;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA | RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x24, 3) == RP2040_OK);
    chip.sram[0] = 0x12;
    chip.sram[1] = 0x34;
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE, RP2040_SRAM_BASE) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 4, RP2040_SPI0_BASE + 8) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 8, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 0x80011) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x40, RP2040_SPI0_BASE + 8) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x44, RP2040_SRAM_BASE + 4) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x48, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x50, 0x88821) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x404, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 3) == RP2040_OK);
    CHECK(rp2040_dma_transfer_byte(&chip, 1) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_dma_advance_spi_approx(NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 0) == RP2040_OK);
    CHECK(chip.peripherals.dma[0].transfer_count == 2 && chip.peripherals.dma[1].transfer_count == 2);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 0x80010) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK);
    CHECK(chip.peripherals.dma[0].transfer_count == 2 && chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 0x80011) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x444, 1) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK);
    CHECK(chip.peripherals.dma[0].transfer_count == 2 && chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK);
    CHECK(chip.peripherals.dma[0].transfer_count == 1 && chip.peripherals.dma[1].transfer_count == 2);
    CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_OK && output == 0x12);
    CHECK(rp2040_spi_exchange(&chip, 0, 0xa5) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_OK && chip.sram[4] == 0xa5);
    CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_OK && output == 0x34);
    CHECK(rp2040_spi_exchange(&chip, 0, 0x5a) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, UINT64_MAX) == RP2040_OK && chip.sram[5] == 0x5a);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x400, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_DMA_BASE + 0x0c, &value) == RP2040_OK && (value & 0x01000000) == 0);
    CHECK((chip.cpu.interrupt_pending & (1u << 11)) != 0);
    CHECK(rp2040_dma_transfer_byte(&chip, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    CHECK(rp2040_dma_advance_spi_approx(&chip, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    return 0;
}

static int test_thumby_display(void)
{
    thumby_display display;
    uint32_t value;
    unsigned pin;
    const uint32_t controls = (1u << 16) | (1u << 17) | (1u << 20);
    new_rom();
    CHECK(thumby_display_init(NULL) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_poll(&display, NULL, 0) == THUMBY_DISPLAY_INVALID_ARGUMENT);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0 | RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0x20) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(chip.peripherals.spi[0].tx_count == 1);
    for (pin = 16; pin <= 20; ++pin) {
        CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + pin * 8 + 4,
                             pin == 18 || pin == 19 ? 1 : 5) == RP2040_OK);
    }
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, controls) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, 1u << 20) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0xa5) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.arguments_remaining == 1);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 8, &value) == RP2040_OK && value == 0xa5);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.addressing_mode == 0);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, 1u << 17) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0x55) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.ram_valid[0][0] && display.controller.ram[0][0] == 0x55);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, 1u << 16) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaa) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(!display.controller.ram_valid[0][1]);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, 1u << 20) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(!display.controller.ram_valid[0][0] && display.reset_asserted);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, 1u << 16) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaa) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(!display.controller.ram_valid[0][0] && chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, 1u << 20) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, (1u << 16) | (1u << 17)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xad) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(display.rejected_frame == 0xad && chip.peripherals.spi[0].tx_count == 1);
    CHECK(thumby_display_set_experimental_ssd1315_iref(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0x30) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.ssd1315_iref == 0x30);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_set_experimental_grayscale_nop(&display, true) == THUMBY_DISPLAY_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, 1u << 20) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.ssd1315_iref_enabled && display.controller.ssd1315_iref == 0);
    CHECK(display.controller.experimental_short_multiplex && display.controller.experimental_grayscale_nop &&
          display.controller.multiplex == 63);
    CHECK(!display.short_multiplex_seen);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, 1u << 20) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xa8) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 1) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(!display.short_multiplex_seen);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaf) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.short_multiplex_seen);
    return 0;
}

static int test_thumby_display_unselected_spi(void)
{
    thumby_display display;
    uint32_t value;
    new_rom();
    CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0 | RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 15) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 20 * 8 + 4, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, 1u << 20) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0x1234) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0xabcd) == THUMBY_DISPLAY_OK);
    CHECK(display.reset_asserted && chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 8, &value) == RP2040_OK && value == 0xabcd);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 16 * 8 + 4, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, 1u << 16) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x14, (1u << 20) | (1u << 16)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xbeef) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0x1234) == THUMBY_DISPLAY_OK);
    CHECK(!display.controller.display_on && chip.peripherals.spi[0].tx_count == 0);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 8, &value) == RP2040_OK && value == 0x1234);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x18, 1u << 16) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaf) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_INPUT_UNAVAILABLE);
    CHECK(chip.peripherals.spi[0].tx_count == 1);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 17 * 8 + 4, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 18 * 8 + 4, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_BANK0_BASE + 19 * 8 + 4, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x24, 1u << 17) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_UNSUPPORTED);
    CHECK(chip.peripherals.spi[0].tx_count == 1 && !display.controller.display_on);
    CHECK(rp2040_spi_exchange(&chip, 0, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaf) == RP2040_OK);
    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
    CHECK(display.controller.display_on);
    return 0;
}

static int test_spi_exchange(void)
{
    uint32_t value;
    uint16_t output;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_spi_peek(NULL, 0, &output) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_spi_peek(&chip, 2, &output) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x0c, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x2024, 3) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x24, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x1000, 0x80) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 4) == RP2040_OK);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0x100 + i) == RP2040_OK);
    }
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x0c, &value) == RP2040_OK && value == 16);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE, 15) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x10, 6) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_OK && output == i);
        CHECK(rp2040_spi_exchange(&chip, 0, (uint16_t)(0x1f0 + i)) == RP2040_OK);
    }
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x0c, &value) == RP2040_OK && value == 15);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 8, 0xaa) == RP2040_OK);
    CHECK(rp2040_spi_exchange(&chip, 0, 0) == RP2040_OK && chip.peripherals.spi[0].rx_overrun);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 8, &value) == RP2040_OK && value == 0xf0 + i);
    }
    CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x20, 2) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(chip.peripherals.spi[0].rx_overrun);
    CHECK(rp2040_write32(&chip, RP2040_SPI0_BASE + 0x20, 1) == RP2040_OK);
    CHECK(!chip.peripherals.spi[0].rx_overrun);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_SPI0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x0c, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_SPI0_BASE + 0x24, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_ssi_automatic_transfers(void)
{
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_advance_ssi(NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_flash_status2(NULL, 2) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x04, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x14, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x35) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 7);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_advance_ssi(&chip, 0) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x2e) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 8, 0x52) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_IO_QSPI) ==
          RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_flash_status2(&chip, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_advance_ssi(&chip, 15) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 15);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 14);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x35) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 32) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 2);
    for (i = 0; i < 17; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xff) == RP2040_OK);
    }
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 16);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xff) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_advance_ssi(&chip, 16 * 16) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 16);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x04, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x14, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x1c, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x35) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x24, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    return 0;
}

static int test_ssi_quad_read(void)
{
    uint32_t value;
    unsigned i;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    for (i = 0; i < 6; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 4 + 8 * i, 0) == RP2040_OK);
    }
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x005f0300) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0x2220) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xeb) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0x2221) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x03) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xeb) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_advance_ssi(&chip, 1000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x001234a0) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_flash_status2(&chip, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x001234a0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x00123400) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x1ffffda0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x24, 0x10000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x001234a0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x24, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x10, 0x12) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x001234a0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 0x10, 0x52) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xeb) == RP2040_OK);
    flash_image[RP2040_FLASH_SIZE - 4] = 0xde;
    flash_image[RP2040_FLASH_SIZE - 3] = 0xad;
    flash_image[RP2040_FLASH_SIZE - 2] = 0xbe;
    flash_image[RP2040_FLASH_SIZE - 1] = 0xef;
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x1ffffca0) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_advance_ssi(&chip, 56) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xdeadbeef);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0xa0002022) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0x2221) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xeb) == RP2040_OK);
    flash_image[0x1234] = 0x12;
    flash_image[0x1235] = 0x34;
    flash_image[0x1236] = 0x56;
    flash_image[0x1237] = 0x78;
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x001234a0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x20, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_advance_ssi(&chip, 55) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x28, &value) == RP2040_OK && value == 7);
    CHECK(!chip.flash.quad_continuous);
    CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
    CHECK(chip.flash.quad_continuous);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0x12345678);
    CHECK(rp2040_set_flash_status2(&chip, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0xeb) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + 0x1234, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    flash_image[0x2000] = 0xd1; /* LDRB r1, [r2, #3] */
    flash_image[0x2001] = 0x78;
    flash_image[0x2002] = 0x13; /* LDRH r3, [r2] */
    flash_image[0x2003] = 0x88;
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0xf4, 0xa0002022) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + 0x1234, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + 0x1234, &value) == RP2040_OK && value == 0x78563412);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + RP2040_FLASH_SIZE - 4, &value) == RP2040_OK &&
          value == 0xefbeadde);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + RP2040_FLASH_SIZE, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + 0x01000000, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_XIP_BASE + 0x1234, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x24, 0x10000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XIP_BASE + 0x1234, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x24, 0) == RP2040_OK);
    chip.cpu.registers[15] = RP2040_XIP_BASE + 0x2000;
    chip.cpu.registers[2] = RP2040_XIP_BASE + 0x1234;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x78);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[3] == 0x3412);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0x03) == RP2040_OK);
    CHECK(rp2040_advance_ssi(&chip, 16) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_reset(&chip) == RP2040_OK && chip.flash.quad_continuous);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI) == RP2040_OK);
    for (i = 0; i < 6; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 4 + 8 * i, 0) == RP2040_OK);
    }
    for (i = 2; i < 6; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 4 * i, 0xd6) == RP2040_OK);
    }
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE, 0x70000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x14, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x200) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3a) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(chip.flash.quad_continuous);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 12, 0x56) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_PADS_QSPI_BASE + 12, 0xd6) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
    CHECK(chip.flash.quad_continuous);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3a) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    for (i = 0; i < 3; ++i) {
        CHECK(rp2040_write32(&chip, RP2040_XIP_SSI_BASE + 0x60, 0) == RP2040_OK);
        CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x60, &value) == RP2040_OK && value == 0xff);
        CHECK(chip.flash.quad_continuous);
    }
    CHECK(rp2040_write32(&chip, RP2040_IO_QSPI_BASE + 0x0c, 0x300) == RP2040_OK);
    CHECK(!chip.flash.quad_continuous);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(!chip.flash.quad_continuous && !chip.flash.status2_configured);
    return 0;
}

static int test_stack_relative_transfers(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0x9301); /* STR r3, [sp, #4] */
    put16(0x102, 0x9a01); /* LDR r2, [sp, #4] */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x100;
    chip.cpu.registers[3] = 0x12345678;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 0x104, &value) == RP2040_OK && value == 0x12345678);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0x12345678);
    CHECK(chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[13] = RP2040_SRAM_BASE + 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + 5 && chip.cpu.registers[15] == 0x100);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[13] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE && chip.cpu.registers[15] == 0x102);
    return 0;
}

static int test_small_immediate_and_or(void)
{
    new_rom();
    put16(0x100, 0x1c48); /* ADDS r0, r1, #1 */
    put16(0x102, 0x1e42); /* SUBS r2, r0, #1 */
    put16(0x104, 0x430a); /* ORRS r2, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[1] = 0x7fffffff;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x80000000);
    CHECK(chip.cpu.negative && !chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 0x7fffffff);
    CHECK(!chip.cpu.negative && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[1] = 0x80000000;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == UINT32_MAX);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[0] = 0;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == UINT32_MAX);
    CHECK(chip.cpu.negative && !chip.cpu.carry && !chip.cpu.overflow);
    return 0;
}

static int test_load_multiple(void)
{
    new_rom();
    put16(0x100, 0xcb85); /* LDMIA r3!, {r0, r2, r7} */
    put16(0x102, 0xcb1a); /* LDMIA r3, {r1, r3, r4} */
    put16(0x104, 0xc800); /* Empty register list is unsupported. */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, 0x11111111) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 4, 0x22222222) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 8, 0x33333333) == RP2040_OK);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[0] == 0x11111111 && chip.cpu.registers[2] == 0x22222222);
    CHECK(chip.cpu.registers[7] == 0x33333333 && chip.cpu.registers[3] == RP2040_SRAM_BASE + 12);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[1] == 0x11111111 && chip.cpu.registers[3] == 0x22222222);
    CHECK(chip.cpu.registers[4] == 0x33333333 && chip.cpu.registers[15] == 0x104);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x104 && chip.cpu.registers[15] == 0x104);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[3] = RP2040_SRAM_BASE + 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + 1 && chip.cpu.registers[15] == 0x100);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4, 0x12345678) == RP2040_OK);
    chip.cpu.registers[3] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    CHECK(chip.cpu.registers[0] == 0x12345678);
    CHECK(chip.cpu.registers[3] == RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4);
    CHECK(chip.cpu.registers[15] == 0x100);
    return 0;
}

static int test_store_multiple(void)
{
    uint32_t value;
    new_rom();
    put16(0x100, 0xc385); /* STMIA r3!, {r0, r2, r7} */
    put16(0x102, 0xc308); /* Base register in list is not modeled. */
    put16(0x104, 0xc300); /* Empty list is unsupported. */
    put16(0x106, 0xc303); /* STMIA r3!, {r0, r1} */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[3] = RP2040_SRAM_BASE;
    chip.cpu.registers[0] = 0x11111111;
    chip.cpu.registers[2] = 0x22222222;
    chip.cpu.registers[7] = 0x77777777;
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[3] == RP2040_SRAM_BASE + 12 && chip.cpu.carry);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE, &value) == RP2040_OK && value == 0x11111111);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 4, &value) == RP2040_OK && value == 0x22222222);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 8, &value) == RP2040_OK && value == 0x77777777);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[15] == 0x102);
    chip.cpu.registers[15] = 0x104;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION && chip.cpu.registers[15] == 0x104);
    chip.cpu.registers[15] = 0x106;
    chip.cpu.registers[3] = RP2040_SRAM_BASE + 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS && chip.cpu.registers[3] == RP2040_SRAM_BASE + 1);
    chip.cpu.registers[3] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.cpu.registers[15] == 0x106 && chip.cpu.registers[3] == RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4);
    CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4, &value) == RP2040_OK &&
          value == 0x11111111);
    return 0;
}

static int test_compare_register(void)
{
    new_rom();
    put16(0x100, 0x4288); /* CMP r0, r1 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[0] = 0x80000000;
    chip.cpu.registers[1] = 1;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[0] == 0x80000000 && chip.cpu.registers[1] == 1);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[0] = 0;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.negative && !chip.cpu.zero && !chip.cpu.carry && !chip.cpu.overflow);
    return 0;
}

static int test_push_pop(void)
{
    uint32_t value;
    const uint32_t top = RP2040_SRAM_BASE + RP2040_SRAM_SIZE;
    new_rom();
    put16(0x100, 0xb512); /* PUSH {r1, r4, lr} */
    put16(0x102, 0xbd09); /* POP {r0, r3, pc} */
    put16(0x104, 0xb500); /* PUSH {lr} */
    put16(0x106, 0xbd00); /* POP {pc} */
    put16(0x108, 0xb400); /* Empty PUSH is unsupported. */
    put16(0x10a, 0xbc00); /* Empty POP is unsupported. */
    put16(0x10c, 0xb401); /* PUSH {r0} */
    put16(0x10e, 0xbc02); /* POP {r1} */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[13] = top;
    chip.cpu.registers[1] = 0x11111111;
    chip.cpu.registers[4] = 0x44444444;
    chip.cpu.registers[14] = 0x105;
    chip.cpu.negative = true;
    chip.cpu.carry = true;
    chip.cpu.overflow = true;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[13] == top - 12 && chip.cpu.registers[15] == 0x102);
    CHECK(rp2040_read32(&chip, top - 12, &value) == RP2040_OK && value == 0x11111111);
    CHECK(rp2040_read32(&chip, top - 8, &value) == RP2040_OK && value == 0x44444444);
    CHECK(rp2040_read32(&chip, top - 4, &value) == RP2040_OK && value == 0x105);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[0] == 0x11111111 && chip.cpu.registers[3] == 0x44444444);
    CHECK(chip.cpu.registers[13] == top && chip.cpu.registers[15] == 0x104);
    CHECK(chip.cpu.negative && !chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[14] = 0x109;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == top - 4);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x108);
    CHECK(chip.cpu.registers[13] == top);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x108 && chip.cpu.registers[13] == top);
    chip.cpu.registers[15] = 0x10a;
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x10a && chip.cpu.registers[13] == top);
    chip.cpu.registers[15] = 0x10c;
    chip.cpu.registers[0] = 0x87654321;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[13] == top - 4);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 0x87654321);
    CHECK(chip.cpu.registers[13] == top && chip.cpu.registers[15] == 0x110);

    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[13] = top + 8;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_WRITE);
    CHECK(chip.fault_address == top && chip.cpu.registers[15] == 0x100);
    CHECK(chip.cpu.registers[13] == top + 8);
    CHECK(rp2040_read32(&chip, top - 4, &value) == RP2040_OK && value == 0x87654321);
    chip.cpu.registers[13] = top - 1;
    CHECK(rp2040_step(&chip) == RP2040_UNALIGNED_ACCESS);
    CHECK(chip.fault_address == top - 13 && chip.cpu.registers[13] == top - 1);
    chip.cpu.registers[15] = 0x102;
    chip.cpu.registers[13] = top - 4;
    CHECK(rp2040_step(&chip) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == top && chip.cpu.registers[15] == 0x102);
    CHECK(chip.cpu.registers[0] == 0x87654321 && chip.cpu.registers[13] == top - 4);
    chip.cpu.registers[15] = 0x106;
    CHECK(rp2040_write32(&chip, top - 4, 0x204) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_INVALID_BRANCH_TARGET);
    CHECK(chip.fault_address == 0x204 && chip.cpu.registers[13] == top - 4);
    CHECK(chip.cpu.registers[15] == 0x106);
    return 0;
}

static int test_register_add_and_xor(void)
{
    new_rom();
    put16(0x100, 0x1888); /* ADDS r0, r1, r2 */
    put16(0x102, 0x4058); /* EORS r0, r3 */
    put16(0x104, 0x4040); /* EORS r0, r0 */
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[1] = 0x7fffffff;
    chip.cpu.registers[2] = 1;
    chip.cpu.registers[3] = 0x80000001;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0x80000000);
    CHECK(chip.cpu.negative && !chip.cpu.zero && !chip.cpu.carry && chip.cpu.overflow);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 1);
    CHECK(!chip.cpu.negative && !chip.cpu.zero && !chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.carry = true;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && chip.cpu.overflow);
    chip.cpu.registers[15] = 0x100;
    chip.cpu.registers[1] = UINT32_MAX;
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 0);
    CHECK(!chip.cpu.negative && chip.cpu.zero && chip.cpu.carry && !chip.cpu.overflow);
    return 0;
}

static int test_watchdog_scratch(void)
{
    unsigned i;
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x0c + 4 * i, &value) == RP2040_OK && value == 0);
        CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x0c + 4 * i, i + 1) == RP2040_OK);
    }
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x101c, 0xff) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x201c, 0x100) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x301c, 0x10) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x1c, &value) == RP2040_OK && value == 0x1ea);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x101c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 8, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x1c, &value) == RP2040_OK && value == 0x1ea);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x28, &value) == RP2040_OK && value == 8);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x1c, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_watchdog_tick_configuration(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_watchdog_tick_status(NULL, true, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_watchdog_tick_status(&chip, true, 512) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_watchdog_tick_status(&chip, true, 7) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0x3e00);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x2c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_watchdog_tick_status(&chip, false, 3) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0x1bff);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x102c, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_watchdog_tick_status(&chip, false, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0x3fe);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x302c, 0x200) == RP2040_OK);
    CHECK(rp2040_set_watchdog_tick_status(&chip, false, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0x1fe);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x202c, 0x200) == RP2040_OK);
    CHECK(rp2040_set_watchdog_tick_status(&chip, true, 0x1ff) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x202c, 0xfffffc00) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0xffffe);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x102c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_watchdog_tick_status(&chip, false, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_WATCHDOG_BASE + 0x2c, &value) == RP2040_OK && value == 0x200);
    return 0;
}

static int test_clock_resus_control(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x78, &value) == RP2040_OK && value == 0xff);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x7c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x78, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2078, 0x101) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x78, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x78, 0x1000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x78, 0x10000) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2078, 0x55) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x1078, 0x0f) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3078, 0x08) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x78, &value) == RP2040_OK && value == 0x52);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x7c, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x1078, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x78, &value) == RP2040_OK && value == 0xff);
    return 0;
}

static int test_xosc_configuration(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_xosc_status(NULL, 0) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_xosc_status(&chip, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 0x0c, &value) == RP2040_OK && value == 0xc4);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE, 0xaa0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 0x0c, 47) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 0x2000, 0xfab000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE, &value) == RP2040_OK && value == 0xfabaa0);
    CHECK(rp2040_set_xosc_status(&chip, 0x1000) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_OK && value == 0x1000);
    CHECK(rp2040_set_xosc_status(&chip, UINT32_C(0x81001000)) == RP2040_OK);
    CHECK(rp2040_set_xosc_status(&chip, 2) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 0x200c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_OK &&
          value == UINT32_C(0x81001000));
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 0x2000, 1) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE, &value) == RP2040_OK && value == 0xfabaa0);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_OK &&
          value == UINT32_C(0x81001000));
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 0x100c, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_xosc_status(&chip, UINT32_C(0x80001000)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE, 0xd1eaa0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_xosc_status(&chip, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 0x1004, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_XOSC_BASE + 8, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 4, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_XOSC_BASE + 0x0c, &value) == RP2040_OK && value == 0xc4);
    return 0;
}

static int test_rosc_random_input(void)
{
    uint32_t value = 42;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_rosc_random_bit(NULL, true) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(value == 42 && chip.fault_address == RP2040_ROSC_BASE + 0x1c);
    CHECK(rp2040_set_rosc_random_bit(&chip, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_set_rosc_random_bit(&chip, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x101c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_ROSC_BASE + 0x1c, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_INPUT_UNAVAILABLE);
    return 0;
}

static int test_clock_mux_configuration(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x30, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x34, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x3c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x40, &value) == RP2040_OK && value == 0x100);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_clock_selected(NULL, RP2040_CLOCK_SYS, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_clock_selected(&chip, (rp2040_clock)2, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 4) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_REF, 3) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_REF, 4) == RP2040_OK);
    CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 4);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x303c, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x203c, 0x21) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x3c, &value) == RP2040_OK && value == 0x21);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 4);
    CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x1030, 0x22) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x34, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x34, &value) == RP2040_OK && value == 0x300);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2040, 0xff) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x40, &value) == RP2040_OK && value == 0x1ff);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x1044, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x44, 1) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x40, &value) == RP2040_OK && value == 0x100);
    return 0;
}

static int test_pll_configuration(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_pll_locked(NULL, RP2040_PLL_SYS, true) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_set_pll_locked(&chip, (rp2040_pll)2, true) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, true) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_PLL_SYS | RP2040_RESET_PLL_USB) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_PLL_USB_BASE + 4, &value) == RP2040_OK && value == 0x2d);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE + 12, &value) == RP2040_OK && value == 0x77000);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 125) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, false) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK && value == 0x80000001u);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 0x3004, 0x21) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE + 4, &value) == RP2040_OK && value == 0x0c);
    CHECK(rp2040_write32(&chip, RP2040_PLL_USB_BASE + 8, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_USB_BASE + 8, &value) == RP2040_OK && value == 0xfff);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 0x200c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE + 0x1000, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE + 4, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_PLL_USB_BASE + 8, &value) == RP2040_OK && value == 0xfff);
    return 0;
}

static int test_peripheral_clocks(void)
{
    static const uint32_t ctrl[] = {0x48, 0x54, 0x60, 0x6c};
    static const uint32_t div[] = {0x58, 0x64, 0x70};
    static const uint32_t selected[] = {0x50, 0x5c, 0x68, 0x74};
    size_t i;
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    for (i = 0; i < sizeof(ctrl) / sizeof(ctrl[0]); ++i) {
        CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + ctrl[i], &value) == RP2040_OK && value == 0);
        CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + ctrl[i], UINT32_MAX) == RP2040_OK);
        CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + ctrl[i], &value) == RP2040_OK &&
              value == (i == 0 ? 0xce0u : 0x130ce0u));
        CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + selected[i], &value) == RP2040_OK && value == 1);
        CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + selected[i], 1) == RP2040_UNMAPPED_WRITE);
    }
    for (i = 0; i < sizeof(div) / sizeof(div[0]); ++i) {
        CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + div[i], &value) == RP2040_OK && value == 0x100);
        CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x2000 + div[i], 0xffff) == RP2040_OK);
        CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + div[i], &value) == RP2040_OK &&
              value == (i == 2 ? 0xffffu : 0x300u));
    }
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x105c, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x54, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x70, &value) == RP2040_OK && value == 0x100);
    return 0;
}

static int test_sio_spinlocks(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x5c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x100, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x17c, &value) == RP2040_OK && value == UINT32_C(0x80000000));
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x100, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x5c, &value) == RP2040_OK && value == UINT32_C(0x80000001));
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x100, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x5c, &value) == RP2040_OK && value == UINT32_C(0x80000000));
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x17c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x17c, &value) == RP2040_OK && value == UINT32_C(0x80000000));
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x180, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x5c, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x5c, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_sio_divider(void)
{
    uint32_t value;
    new_rom();
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_advance_divider(NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x60, 123456) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x64, 321) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x68, &value) == RP2040_OK && value == 123456);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x6c, &value) == RP2040_OK && value == 321);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_advance_divider(&chip, 7) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_advance_divider(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == 192);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK && value == 384);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 1);

    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x68, (uint32_t)-123456) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 7) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x6c, 321) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 7) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_advance_divider(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == (uint32_t)-192);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK && value == (uint32_t)-384);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x6c, (uint32_t)-321) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == (uint32_t)-192);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK && value == 384);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x64, 2) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK &&
          value == (uint32_t)-123456 / 2);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x68, UINT32_C(0x80000000)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x6c, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK &&
          value == UINT32_C(0x80000000));
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == 0);

    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x64, 0) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 8) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x74, 42) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == 42);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x60, 10) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x70, 7) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 100) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x70, &value) == RP2040_OK && value == 7);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x78, 0) == RP2040_UNMAPPED_WRITE);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x1078, &value) == RP2040_UNMAPPED_READ);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x78, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x74, &value) == RP2040_OK && value == 0);
    return 0;
}

static int test_machine_bootrom(const char *logo_path, const char *thumby_logo_path, const char *font_path)
{
    static thumby_machine machine;
    static const uint8_t test_id[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    const thumby_machine_timing timing = { 1, 2, 0 };
    reserved_probe probe = { 0, 0, 0, 0, RP2040_OK };
    thumby_machine_status status;
    size_t completed;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash_image, sizeof(flash_image)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_status2(&machine.chip, 2) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x24da) &&
          machine.chip.fault_address == RP2040_SIO_BASE + 8);
    /* Explicit test input: QSPI select and data pins are high, clock is low. */
    CHECK(rp2040_set_qspi_inputs(&machine.chip, 0x3e) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    if (status != THUMBY_MACHINE_CPU_ERROR || machine.cpu_status != RP2040_INPUT_UNAVAILABLE)
        fprintf(stderr, "machine boot: status %d cpu %d clock %d pc %08x address %08x steps %zu\n",
                status, machine.cpu_status, machine.clock_status, machine.chip.cpu.registers[15],
                machine.chip.fault_address, completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_RESETS_BASE + 8);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002d756));
    /* Test-only readiness assumptions; these do not model oscillator or PLL timing. */
    CHECK(rp2040_set_reset_done_inputs(&machine.chip, UINT32_C(0x003c7ffe)) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002b944) &&
          machine.chip.fault_address == RP2040_XOSC_BASE + 4);
    CHECK(rp2040_set_xosc_status(&machine.chip, UINT32_C(0x80001000)) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x38);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_REF, 1) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_PLL_SYS_BASE);
    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_PLL_USB_BASE);
    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_USB, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x38);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_REF, 4) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNMAPPED_READ);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002a768) &&
          machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
    /* Research-only hypothesis: this clock slot reads zero and ignores writes. */
    CHECK(rp2040_set_reserved_handlers(&machine.chip, experimental_clock_read,
                                       experimental_clock_write, &probe) == RP2040_OK);
    CHECK(rp2040_set_reset_done_inputs(&machine.chip, RP2040_RESET_BITS) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x200004a6) &&
          machine.chip.fault_address == RP2040_XIP_SSI_BASE + 0x60);
    CHECK(probe.reads == 1 && probe.writes == 2 && !machine.chip.flash.quad_continuous);
    CHECK(rp2040_set_flash_unique_id(&machine.chip, test_id) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNMAPPED_WRITE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x26b8) &&
          machine.chip.fault_address == RP2040_USBCTRL_REGS_BASE + 0x88);
    /* Research-only hypothesis: this zero write to the USB slot has no effect. */
    CHECK(rp2040_set_reserved_handlers(&machine.chip, experimental_clock_read,
                                       experimental_slots_write, &probe) == RP2040_OK);
    CHECK(rp2040_set_usb_disconnected(&machine.chip, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002c01a) &&
          machine.chip.fault_address == RP2040_RTC_BASE + 0x0c);
    CHECK(probe.address == 1 && (machine.chip.peripherals.usb_main_ctrl & 1u) != 0 &&
          (machine.chip.peripherals.usb_sie_ctrl & UINT32_C(0x10000)) != 0);
    CHECK(rp2040_set_rtc_active(&machine.chip, false) == RP2040_OK);
    status = thumby_machine_run(&machine, 1000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.fault_address == RP2040_RTC_BASE + 0x0c &&
          (machine.chip.peripherals.rtc_ctrl & 0x11u) == 0x11u);
    CHECK(rp2040_complete_rtc_load(&machine.chip, machine.chip.peripherals.rtc_setup[0],
                                   machine.chip.peripherals.rtc_setup[1]) == RP2040_OK);
    CHECK(rp2040_set_rtc_active(&machine.chip, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002a78a) &&
          machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_PLL_SYS_BASE);
    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_PLL_SYS_BASE);
    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
    CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
          machine.chip.fault_address == RP2040_SIO_BASE + 4 && machine.chip.cpu.registers[2] == 15);
    /* Test-only board levels: GPIO 15 high for the hardware-ID read. */
    CHECK(thumby_machine_set_buttons(&machine, 0, 1u << 15) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run(&machine, 1, 0, &timing, &completed) == THUMBY_MACHINE_OK && completed == 1);
    CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
    status = thumby_machine_run(&machine, 10000000, 0, &timing, &completed);
    if (status != THUMBY_MACHINE_WAITING)
        fprintf(stderr, "machine timer wait: status %d cpu %d display %d pc %08x address %08x steps %zu\n",
                status, machine.cpu_status, machine.display_status, machine.chip.cpu.registers[15],
                machine.chip.fault_address, completed);
    CHECK(status == THUMBY_MACHINE_WAITING && machine.cpu_status == RP2040_WAITING_EVENT);
    CHECK(machine.chip.cpu.registers[15] == UINT32_C(0x1002b282) &&
          machine.chip.peripherals.timer_armed == 8);
    {
        const thumby_machine_timing tick = { 1, 2, 1 };
        thumby_machine_timing alarm = { 0, 0,
            (uint32_t)(machine.chip.peripherals.timer_alarm[3] -
                       (uint32_t)machine.chip.peripherals.timer_time) };
        CHECK(alarm.timer_microseconds != 0);
        CHECK(thumby_machine_advance(&machine, &alarm) == THUMBY_MACHINE_OK);
        status = thumby_machine_run(&machine, 10000000, 0, &tick, &completed);
        if (status != THUMBY_MACHINE_DISPLAY_ERROR)
            fprintf(stderr, "machine display: status %d cpu %d display %d pc %08x address %08x steps %zu\n",
                    status, machine.cpu_status, machine.display_status, machine.chip.cpu.registers[15],
                    machine.chip.fault_address, completed);
        CHECK(status == THUMBY_MACHINE_DISPLAY_ERROR &&
              machine.display_status == THUMBY_DISPLAY_UNSUPPORTED &&
              machine.display.rejected_frame == 0xad);
        CHECK(machine.display.controller.multiplex == 39 && machine.display.controller.segment_remap &&
              machine.display.controller.com_remap && machine.display.controller.charge_pump == 0x14);
        CHECK(thumby_display_set_experimental_ssd1315_iref(&machine.display, true) == THUMBY_DISPLAY_OK);
        CHECK(thumby_display_poll(&machine.display, &machine.chip, 0) == THUMBY_DISPLAY_OK);
        CHECK(thumby_machine_set_experimental_dma(&machine, true) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_advance(&machine, &tick) == THUMBY_MACHINE_OK);
        for (completed = 0; completed < 60000; ++completed) {
            status = thumby_machine_step(&machine, 0);
            if (status != THUMBY_MACHINE_OK ||
                ((machine.chip.peripherals.dma[0].control & UINT32_C(0x01000000)) != 0 &&
                 (machine.chip.peripherals.dma[1].control & UINT32_C(0x01000000)) != 0))
                break;
            CHECK(thumby_machine_advance(&machine, &tick) == THUMBY_MACHINE_OK);
        }
        CHECK(machine.display.controller.ssd1315_iref == 0x30);
        CHECK(status == THUMBY_MACHINE_OK && completed < 60000);
        CHECK((machine.chip.peripherals.dma[0].control & UINT32_C(0x01000000)) != 0 &&
              (machine.chip.peripherals.dma[1].control & UINT32_C(0x01000000)) != 0 &&
              machine.chip.peripherals.dma[0].transfer_count == 360 &&
              machine.chip.peripherals.dma[1].transfer_count == 360);
        {
            thumby_framebuffer frame;
            uint8_t expected[THUMBY_FRAMEBUFFER_SIZE];
            CHECK(machine.chip.peripherals.dma[0].read_addr >= RP2040_SRAM_BASE &&
                  machine.chip.peripherals.dma[0].read_addr - RP2040_SRAM_BASE <=
                      RP2040_SRAM_SIZE - sizeof(expected));
            memcpy(expected, &machine.chip.sram[machine.chip.peripherals.dma[0].read_addr -
                                                RP2040_SRAM_BASE], sizeof(expected));
            CHECK(machine.chip.peripherals.spi[0].tx_count == 0 &&
                  machine.chip.peripherals.spi[0].rx_count == 0);
            CHECK(thumby_machine_advance(&machine, &tick) == THUMBY_MACHINE_OK);
            status = thumby_machine_run(&machine, 1000, 0, &tick, &completed);
            if (status != THUMBY_MACHINE_OK)
                fprintf(stderr, "first DMA frame: status %d cpu %d display %d clock %d pc %08x address %08x steps %zu\n",
                        status, machine.cpu_status, machine.display_status, machine.clock_status,
                        machine.chip.cpu.registers[15], machine.chip.fault_address, completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 1000);
            CHECK(machine.chip.peripherals.dma_interrupt_raw == 3);
            CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_OK);
            CHECK(memcmp(frame.pixels, expected, sizeof(expected)) == 0);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 1000000);
            status = thumby_machine_run(&machine, 40000000, 0, &tick, &completed);
            if (status != THUMBY_MACHINE_CPU_ERROR || machine.cpu_status != RP2040_INPUT_UNAVAILABLE)
                fprintf(stderr, "machine DMA: status %d cpu %d display %d clock %d pc %08x address %08x steps %zu\n",
                        status, machine.cpu_status, machine.display_status, machine.clock_status,
                        machine.chip.cpu.registers[15], machine.chip.fault_address, completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44 &&
                  machine.chip.cpu.registers[15] == UINT32_C(0x1002a78a) &&
                  machine.chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0);
            CHECK(machine.chip.peripherals.dma[0].transfer_count == 0 &&
                  machine.chip.peripherals.dma[1].transfer_count == 0);
            CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44 &&
                  machine.chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0x21);
            CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44 &&
                  machine.chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0x20);
            CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44 &&
                  machine.chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 1);
            CHECK(rp2040_set_clock_selected(&machine.chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 5000000);
            {
                uint8_t logo[THUMBY_WIDTH * 3];
                FILE *file = fopen(logo_path, "rb");
                CHECK(file != NULL);
                CHECK(fread(logo, 1, sizeof(logo), file) == sizeof(logo));
                CHECK(fgetc(file) == EOF && !ferror(file));
                CHECK(fclose(file) == 0);
                CHECK(thumby_display_snapshot(&machine.display, &frame) == THUMBY_DISPLAY_OK);
                CHECK(memcmp(frame.pixels, logo, sizeof(logo)) == 0);
            }
            CHECK(thumby_machine_set_experimental_clock_mux(&machine, true) == THUMBY_MACHINE_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 20000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 20000000);
            {
                thumby_framebuffer later;
                CHECK(thumby_display_snapshot(&machine.display, &later) == THUMBY_DISPLAY_OK);
                CHECK(memcmp(frame.pixels, later.pixels, sizeof(frame.pixels)) == 0);
            }
            status = thumby_machine_run(&machine, 70000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 10000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 10000000);
            {
                uint8_t logo[THUMBY_WIDTH * 3];
                thumby_framebuffer expected_logo, actual;
                FILE *file = fopen(thumby_logo_path, "rb");
                CHECK(file != NULL);
                CHECK(fread(logo, 1, sizeof(logo), file) == sizeof(logo));
                CHECK(fgetc(file) == EOF && !ferror(file));
                CHECK(fclose(file) == 0);
                CHECK(thumby_framebuffer_fill(&expected_logo, 0));
                CHECK(thumby_framebuffer_blit(&expected_logo, logo, sizeof(logo), 0, 5, THUMBY_WIDTH, 24,
                                              -1, false, false));
                CHECK(thumby_display_snapshot(&machine.display, &actual) == THUMBY_DISPLAY_OK);
                CHECK(memcmp(actual.pixels, expected_logo.pixels, sizeof(actual.pixels)) == 0);
            }
            status = thumby_machine_run(&machine, 10000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_OK && completed == 10000000);
            {
                uint8_t font[480];
                static const uint8_t text[] = "Start";
                thumby_framebuffer expected_text, actual;
                unsigned x, y;
                FILE *file = fopen(font_path, "rb");
                CHECK(file != NULL);
                CHECK(fread(font, 1, sizeof(font), file) == sizeof(font));
                CHECK(fgetc(file) == EOF && !ferror(file));
                CHECK(fclose(file) == 0);
                CHECK(thumby_framebuffer_fill(&expected_text, 0));
                CHECK(thumby_framebuffer_text(&expected_text, font, sizeof(font), 5, 7, 1,
                                              text, sizeof(text) - 1, 22, 30, 1));
                CHECK(thumby_display_snapshot(&machine.display, &actual) == THUMBY_DISPLAY_OK);
                for (y = 30; y < 37; ++y) {
                    for (x = 22; x < 51; ++x) {
                        int expected_pixel, actual_pixel;
                        CHECK(thumby_framebuffer_get(&expected_text, (int)x, (int)y, &expected_pixel));
                        CHECK(thumby_framebuffer_get(&actual, (int)x, (int)y, &actual_pixel));
                        CHECK(expected_pixel == actual_pixel);
                    }
                }
            }
            CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_A, 0) == THUMBY_MACHINE_OK);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNMAPPED_WRITE &&
                  machine.chip.fault_address == RP2040_PSM_BASE + 0x2004 &&
                  machine.chip.cpu.registers[3] == UINT32_C(0x10000) &&
                  machine.chip.peripherals.watchdog_scratch[0] == 1);
            CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
            status = thumby_machine_run(&machine, 100000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNMAPPED_WRITE &&
                  machine.chip.fault_address == RP2040_PSM_BASE + 0x2004 &&
                  machine.chip.cpu.registers[3] == UINT32_C(0x10000) &&
                  machine.chip.peripherals.watchdog_scratch[0] == 1);
            CHECK(rp2040_set_experimental_core1_dormant(&machine.chip, true) == RP2040_OK);
            status = thumby_machine_run(&machine, 1000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNSUPPORTED_INSTRUCTION &&
                  machine.chip.cpu.registers[15] == UINT32_C(0x23ac) &&
                  machine.chip.fault_instruction == UINT16_C(0xbe1b) &&
                  machine.chip.peripherals.watchdog_scratch[0] == 1);
            CHECK(rom[0xb6] == 'R' && rom[0xb7] == 'P' &&
                  rom[0xb8] == 0xad && rom[0xb9] == 0x23);
            {
                uint8_t expected_write[256];
                uint32_t offset = machine.chip.cpu.registers[0];
                uint32_t source = machine.chip.cpu.registers[1];
                CHECK(machine.chip.cpu.registers[2] == sizeof(expected_write));
                CHECK(offset <= RP2040_FLASH_SIZE - sizeof(expected_write));
                CHECK(source >= RP2040_SRAM_BASE && source - RP2040_SRAM_BASE <=
                      RP2040_SRAM_SIZE - sizeof(expected_write));
                memcpy(expected_write, machine.chip.sram + source - RP2040_SRAM_BASE, sizeof(expected_write));
                CHECK(rp2040_set_experimental_editor_flash_program(&machine.chip, flash_image,
                                                                   sizeof(flash_image)) == RP2040_OK);
                CHECK(thumby_machine_run(&machine, 1, 0, &tick, &completed) == THUMBY_MACHINE_OK && completed == 1);
                CHECK(memcmp(flash_image + offset, expected_write, sizeof(expected_write)) == 0);
            }
            {
                static const size_t budgets[] = {
                    10000000, 1000000, 2000000, 1000000,
                    30000000, 1000000, 100000000, 1000000
                };
                size_t i;
                for (i = 0; i < sizeof(budgets) / sizeof(budgets[0]); ++i) {
                    status = thumby_machine_run(&machine, budgets[i], 0, &tick, &completed);
                    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                          machine.chip.fault_address == RP2040_PLL_SYS_BASE);
                    if (i >= 2) CHECK(machine.chip.peripherals.watchdog_scratch[0] == 0);
                    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
                }
            }
            status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
            CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                  machine.chip.fault_address == RP2040_ROSC_BASE + 0x1c &&
                  machine.chip.peripherals.watchdog_scratch[0] == 0);
            CHECK(rp2040_set_rosc_random_bit(&machine.chip, false) == RP2040_OK);
            {
                unsigned i;
                uint32_t fingerprint = UINT32_C(2166136261);
                thumby_framebuffer actual;
                for (i = 0; i < 2; ++i) {
                    status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
                    CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_INPUT_UNAVAILABLE &&
                          machine.chip.fault_address == RP2040_PLL_SYS_BASE);
                    CHECK(rp2040_set_pll_locked(&machine.chip, RP2040_PLL_SYS, true) == RP2040_OK);
                }
                status = thumby_machine_run(&machine, 100000000, 0, &tick, &completed);
                CHECK(status == THUMBY_MACHINE_OK && completed == 100000000);
                CHECK(thumby_display_snapshot(&machine.display, &actual) == THUMBY_DISPLAY_OK);
                for (i = 0; i < THUMBY_WIDTH * 3; ++i) {
                    fingerprint = (fingerprint ^ actual.pixels[i]) * UINT32_C(16777619);
                }
                CHECK(fingerprint == UINT32_C(0x62208791));
                CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_A, 0) == THUMBY_MACHINE_OK);
                status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
                CHECK(status == THUMBY_MACHINE_CPU_ERROR && machine.cpu_status == RP2040_UNMAPPED_WRITE &&
                      machine.chip.fault_address == UINT32_C(0x4005007c));
                CHECK(rp2040_set_experimental_pwm_silent(&machine.chip, true) == RP2040_OK);
                status = thumby_machine_run(&machine, 5000000, 0, &tick, &completed);
                CHECK(status == THUMBY_MACHINE_OK && completed == 5000000);
                CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
                status = thumby_machine_run(&machine, 50000000, 0, &tick, &completed);
                CHECK(status == THUMBY_MACHINE_OK && completed == 50000000);
                {
                    static const uint8_t score[] = "00000";
                    uint8_t font[480];
                    thumby_framebuffer expected, before, after;
                    unsigned x, y;
                    FILE *file = fopen(font_path, "rb");
                    CHECK(file != NULL && fread(font, 1, sizeof(font), file) == sizeof(font));
                    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
                    CHECK(thumby_framebuffer_fill(&expected, 0));
                    CHECK(thumby_framebuffer_text(&expected, font, sizeof(font), 5, 7, 1,
                                                  score, sizeof(score) - 1, 38, 4, 1));
                    CHECK(thumby_display_snapshot(&machine.display, &before) == THUMBY_DISPLAY_OK);
                    for (y = 4; y < 11; ++y) {
                        for (x = 38; x < 67; ++x) {
                            int actual_pixel, expected_pixel;
                            CHECK(thumby_framebuffer_get(&before, (int)x, (int)y, &actual_pixel));
                            CHECK(thumby_framebuffer_get(&expected, (int)x, (int)y, &expected_pixel));
                            CHECK(actual_pixel == expected_pixel);
                        }
                    }
                    CHECK(thumby_machine_set_buttons(&machine, THUMBULATOR_BUTTON_DOWN, 0) == THUMBY_MACHINE_OK);
                    status = thumby_machine_run(&machine, 80000000, 0, &tick, &completed);
                    CHECK(status == THUMBY_MACHINE_OK && completed == 80000000);
                    CHECK(thumby_display_snapshot(&machine.display, &after) == THUMBY_DISPLAY_OK);
                    CHECK(memcmp(before.pixels, after.pixels, sizeof(before.pixels)) != 0);
                }
            }
        }
    }
    return 0;
}

static int test_bootrom(const char *path, const char *firmware_path, const char *logo_path,
                        const char *thumby_logo_path, const char *font_path)
{
    thumby_display display;
    FILE *file = fopen(path, "rb");
    unsigned i;
    uint32_t value;
    uint32_t expected_halfword;
    CHECK(file != NULL);
    CHECK(fread(rom, 1, sizeof(rom), file) == sizeof(rom));
    CHECK(fgetc(file) == EOF && !ferror(file));
    CHECK(fclose(file) == 0);
    file = fopen(firmware_path, "rb");
    CHECK(file != NULL);
    CHECK(fread(firmware_uf2, 1, sizeof(firmware_uf2), file) == sizeof(firmware_uf2));
    CHECK(fgetc(file) == EOF && !ferror(file));
    CHECK(fclose(file) == 0);
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_OK);
    CHECK(test_machine_bootrom(logo_path, thumby_logo_path, font_path) == 0);
    CHECK(thumby_firmware_decode_uf2(firmware_uf2, sizeof(firmware_uf2),
                                     flash_image, sizeof(flash_image)) == THUMBY_FIRMWARE_OK);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(chip.cpu.registers[13] == 0x20041f00);
    CHECK(chip.cpu.registers[15] == 0xea);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa0, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0xa4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SYSCFG_BASE, UINT32_MAX) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SYSCFG_BASE + 4, UINT32_MAX) == RP2040_OK);
    for (i = 0; i < 19; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0xf8);
    CHECK(chip.cpu.registers[1] == 0x40064008);
    CHECK(chip.cpu.registers[12] == 0xf7);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa0, &value) == RP2040_OK && value == UINT32_MAX);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0xa4, &value) == RP2040_OK && value == 0x7fff);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_read32(&chip, RP2040_SYSCFG_BASE + 4, &value) == RP2040_OK && value == 0);
    for (i = 0; i < 8; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x19e);
    CHECK(chip.cpu.registers[0] == 0x100);
    CHECK(chip.cpu.registers[1] == 0x4000c000);
    CHECK(chip.cpu.registers[2] == 0x4000f000);
    for (i = 0; i < 13; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x11a);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x100);
    for (i = 0; i < 4; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_PADS_BANK0_BASE + 0x6c + i * 4, &value) == RP2040_OK);
        CHECK(value == 0x16);
    }
    for (i = 0; i < 4; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[7] == RP2040_WATCHDOG_BASE + 0x2c);
    CHECK(chip.cpu.registers[15] == 0x249c);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(chip.cpu.registers[13] == 0x20041ee8);
    CHECK(rp2040_read32(&chip, 0x20041efc, &value) == RP2040_OK && value == 0x135);
    for (i = 0; i < 3; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x198 && chip.cpu.registers[0] == 0x00200240);
    for (i = 0; i < 3; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x19e);
    for (i = 0; i < 9; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x24ac && chip.cpu.zero);
    CHECK(rp2040_read32(&chip, RP2040_RESETS_BASE + 8, &value) == RP2040_OK && value == 0x00200340);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x24c0);
    for (i = 0; i < 817; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x24da);
    CHECK(rp2040_step(&chip) == RP2040_INPUT_UNAVAILABLE);
    CHECK(chip.fault_address == RP2040_SIO_BASE + 8 && chip.fault_instruction == 0x6883);
    CHECK(rp2040_set_qspi_inputs(&chip, 2) == RP2040_OK);
    for (i = 0; i < 5; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[2] == 1 && chip.cpu.registers[15] == 0x24e4);
    for (i = 0; i < 159; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x23b4);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[15] == 0x23b6);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    expected_halfword = chip.cpu.registers[3] & 0xffff;
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, chip.cpu.registers[7], &value) == RP2040_OK &&
          (value & 0xffff) == expected_halfword);
    for (i = 0; i < 3; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x23c2 && chip.cpu.registers[3] == 0x18000000);
    for (i = 0; i < 12; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x23da);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE, &value) == RP2040_OK && value == 0x70000);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x10, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0x14, &value) == RP2040_OK && value == 6);
    for (i = 0; i < 4141; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x17a2);
    CHECK(chip.cpu.registers[7] == 0);
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 0x0c, &value) == RP2040_OK &&
          (value & 0x300) == 0x300);
    {
        unsigned writes = 0;
        for (i = 0; i < 10000; ++i) {
            if (chip.cpu.registers[15] == 0x17a2) {
                if (writes == 4) {
                    break;
                }
                ++writes;
            }
            CHECK(rp2040_step(&chip) == RP2040_OK);
        }
        CHECK(i < 10000 && writes == 4);
    }
    CHECK(rp2040_read32(&chip, RP2040_IO_QSPI_BASE + 0x0c, &value) == RP2040_OK &&
          (value & 0x300) == 0x200);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_PERIPHERAL);
    CHECK(chip.fault_address == RP2040_XIP_SSI_BASE + 0x60 && chip.fault_instruction == 0x6627);
    CHECK(rp2040_attach_flash(&chip, flash_image, sizeof(flash_image)) == RP2040_OK);
    CHECK(rp2040_set_flash_status2(&chip, 2) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0x3e) == RP2040_OK);
    {
        for (i = 0; i < 100000 && chip.cpu.registers[15] != 0x2350; ++i) {
            CHECK(rp2040_step(&chip) == RP2040_OK);
        }
        CHECK(i < 100000);
    }
    CHECK(memcmp(chip.sram + RP2040_SRAM_SIZE - 256, flash_image, 256) == 0);
    {
        rp2040_status status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1000021c); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) {
                status = rp2040_advance_ssi(&chip, 1);
            }
        }
        CHECK(i > 20000 && i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1000021c));
        CHECK(rp2040_read32(&chip, RP2040_VTOR, &value) == RP2040_OK && value == 0x10000100);
        CHECK(chip.cpu.registers[13] == 0x20042000);
        CHECK(memcmp(chip.sram + 0xc0, flash_image + 0x446c0, 0x5be4) == 0);
        CHECK(chip.flash.quad_continuous);
        CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf0, &value) == RP2040_OK && value == 1);
        CHECK(rp2040_read32(&chip, RP2040_XIP_SSI_BASE + 0xf4, &value) == RP2040_OK && value != 0x03000000);
        value = chip.cpu.registers[1];
        CHECK((value & 1u) != 0);
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.cpu.registers[15] == (value & ~UINT32_C(1)) && chip.cpu.registers[14] == 0x1000021f);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002d756));
        CHECK(chip.fault_instruction == 0x68a2 && chip.fault_address == RP2040_RESETS_BASE + 8);
        CHECK(chip.peripherals.reset_control == UINT32_C(0x01c38001));
        CHECK(rp2040_set_reset_done_inputs(&chip, UINT32_C(0x003c7ffe)) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b944));
        CHECK(chip.fault_instruction == 0x685a && chip.fault_address == RP2040_XOSC_BASE + 4);
        CHECK(chip.peripherals.xosc_ctrl == 0xfabaa0 && chip.peripherals.xosc_startup == 0xbc0);
        CHECK(chip.peripherals.watchdog_tick_control == 0x20c);
        CHECK(chip.peripherals.clock_sys_resus_ctrl == 0);
        CHECK(rp2040_set_xosc_status(&chip, 0x1000) == RP2040_OK);
        for (i = 0; i < 100 && (i == 0 || chip.cpu.registers[15] != UINT32_C(0x1002b944)); ++i) {
            CHECK(rp2040_step(&chip) == RP2040_OK);
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        }
        CHECK(i > 1 && i < 100);
        CHECK(rp2040_set_xosc_status(&chip, UINT32_C(0x80001000)) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a840));
        CHECK(chip.fault_instruction == 0x6c6b && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 0) == RP2040_OK);
        for (i = 0; i < 100 && (i == 0 || chip.cpu.registers[15] != UINT32_C(0x1002a840)); ++i) {
            CHECK(rp2040_step(&chip) == RP2040_OK);
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        }
        CHECK(i > 1 && i < 100);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a84c));
        CHECK(chip.fault_instruction == 0x6bac && chip.fault_address == RP2040_CLOCKS_BASE + 0x38);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_REF, 0) == RP2040_OK);
        for (i = 0; i < 100 && (i == 0 || chip.cpu.registers[15] != UINT32_C(0x1002a84c)); ++i) {
            CHECK(rp2040_step(&chip) == RP2040_OK);
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        }
        CHECK(i > 1 && i < 100);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_REF, 1) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002b7b2); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b7b2));
        CHECK(chip.peripherals.divider.dividend == 12 && chip.peripherals.divider.divisor == 1);
        CHECK(chip.peripherals.divider.quotient == 12 && chip.peripherals.divider.remainder == 0);
        value = (uint32_t)((uint64_t)chip.cpu.registers[1] * chip.cpu.registers[0]);
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x4341);
        CHECK(chip.cpu.registers[1] == value && chip.cpu.registers[15] == UINT32_C(0x1002b7b4));
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b818));
        CHECK(chip.fault_instruction == 0x6821 && chip.fault_address == RP2040_PLL_SYS_BASE);
        CHECK(chip.peripherals.pll[RP2040_PLL_SYS].fbdiv == 125);
        CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, false) == RP2040_OK);
        for (i = 0; i < 100 && (i == 0 || chip.cpu.registers[15] != UINT32_C(0x1002b818)); ++i) {
            CHECK(rp2040_step(&chip) == RP2040_OK);
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
            CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        }
        CHECK(i > 1 && i < 100);
        CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, true) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b818));
        CHECK(chip.fault_instruction == 0x6821 && chip.fault_address == RP2040_PLL_USB_BASE);
        CHECK(chip.peripherals.pll[RP2040_PLL_SYS].prim == 0x62000);
        CHECK(chip.peripherals.pll[RP2040_PLL_USB].fbdiv == 40);
        CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_USB, true) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7b8));
        CHECK(chip.fault_instruction == 0x68a2 && chip.fault_address == RP2040_CLOCKS_BASE + 0x38);
        CHECK(chip.peripherals.clock_ctrl[RP2040_CLOCK_REF] == 2);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_REF, 4) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7b8));
        CHECK(chip.fault_instruction == 0x68a2 && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
        CHECK((chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] & 1u) == 1);
        CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_UNMAPPED_READ);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a768));
        CHECK(chip.fault_instruction == 0x6863 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
        CHECK(chip.peripherals.pll[RP2040_PLL_USB].prim == 0x52000);
        /* Explore one unverified read-zero/write-ignored hypothesis in this test only. */
        chip.cpu.registers[3] = 0;
        chip.cpu.registers[15] += 2;
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_UNMAPPED_WRITE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a76e));
        CHECK(chip.fault_instruction == 0x6060 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
        chip.cpu.registers[15] += 2;
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_UNMAPPED_WRITE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7cc));
        CHECK(chip.fault_instruction == 0x6066 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
        chip.cpu.registers[15] += 2;
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        CHECK(rp2040_set_reset_done_inputs(&chip, RP2040_RESET_BITS) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002b758); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b758));
        CHECK(rp2040_step(&chip) == RP2040_OK);
        CHECK(chip.fault_instruction == 0xf3bf && chip.cpu.registers[15] == UINT32_C(0x1002b75c));
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002a6ee); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a6ee));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0xc302);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002ad10); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002ad10));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x6013);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002a5d8); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a5d8));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0xf3ef);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002b574); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b574));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x6213);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002aa8a); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002aa8a));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x6018);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002aa8e); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002aa8e));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x6018);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK &&
                    chip.cpu.registers[15] != UINT32_C(0x1002b448); ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_OK);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b448));
        CHECK(rp2040_step(&chip) == RP2040_OK && chip.fault_instruction == 0x6013);
        CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
        CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
        status = RP2040_OK;
        for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
            status = rp2040_step(&chip);
            if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
            if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
        }
        CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
        CHECK(chip.cpu.registers[15] == UINT32_C(0x200004a6));
        CHECK(chip.fault_instruction == 0x6611 && chip.fault_address == RP2040_XIP_SSI_BASE + 0x60);
        CHECK(chip.cpu.registers[1] == 0x4b && !chip.flash.quad_continuous);
        {
            {
                static const uint8_t test_id[8] = {0, 1, 2, 3, 4, 5, 6, 7};
                CHECK(rp2040_set_flash_unique_id(&chip, test_id) == RP2040_OK);
            }
            status = RP2040_OK;
            for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 1000000 && status == RP2040_UNMAPPED_WRITE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x26b8));
            CHECK(chip.fault_instruction == 0xc03a &&
                  chip.fault_address == RP2040_USBCTRL_REGS_BASE + 0x88);
            CHECK(chip.cpu.registers[0] == RP2040_USBCTRL_REGS_BASE + 0x80);
            CHECK(chip.cpu.registers[4] == 0 && chip.cpu.registers[5] == 0);
            CHECK(rp2040_set_usb_disconnected(&chip, true) == RP2040_OK);
            /* Test-only hypothesis: the reserved-slot write has no effect. */
            CHECK(rp2040_write32(&chip, RP2040_USBCTRL_REGS_BASE + 0x8c, chip.cpu.registers[5]) == RP2040_OK);
            chip.cpu.registers[0] += 16;
            chip.cpu.registers[15] += 2;
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
            CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002c01a));
            CHECK(chip.fault_instruction == 0x68d8 && chip.fault_address == RP2040_RTC_BASE + 0x0c);
            /* Test-only assumption: the disabled RTC has stopped. */
            CHECK(rp2040_set_rtc_active(&chip, false) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 1000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 1000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.fault_instruction == 0x68d8 && chip.fault_address == RP2040_RTC_BASE + 0x0c);
            CHECK((chip.peripherals.rtc_ctrl & 0x11u) == 0x11u);
            /* Test-only assumption: the load completes and the RTC starts. */
            CHECK(rp2040_complete_rtc_load(&chip, chip.peripherals.rtc_setup[0],
                                           chip.peripherals.rtc_setup[1]) == RP2040_OK);
            CHECK(rp2040_set_rtc_active(&chip, true) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a78a));
            CHECK(chip.fault_instruction == 0x68a3 && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
            CHECK(chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0);
            /* Test-only assumption: the system clock has switched to the reference clock. */
            CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7b8));
            CHECK(chip.fault_instruction == 0x68a2 && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
            CHECK(chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0x21);
            /* Test-only assumption: the system clock has switched to the auxiliary source. */
            CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b7c2));
            CHECK(chip.fault_instruction == 0x6822 && chip.fault_address == RP2040_PLL_SYS_BASE);
            CHECK(chip.peripherals.pll[RP2040_PLL_SYS].cs == 1 &&
                  chip.peripherals.pll[RP2040_PLL_SYS].pwr == 4 &&
                  chip.peripherals.pll[RP2040_PLL_SYS].fbdiv == 125);
            /* Test-only assumption: the newly configured system PLL has locked. */
            CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b818));
            CHECK(chip.fault_instruction == 0x6821 && chip.fault_address == RP2040_PLL_SYS_BASE);
            /* Test-only assumption: lock remains asserted after post-divider setup. */
            CHECK(rp2040_set_pll_locked(&chip, RP2040_PLL_SYS, true) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a78a));
            CHECK(chip.fault_instruction == 0x68a3 && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
            CHECK(chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 0x20);
            /* Test-only assumption: the reference clock has been selected again. */
            CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 1) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7b8));
            CHECK(chip.fault_instruction == 0x68a2 && chip.fault_address == RP2040_CLOCKS_BASE + 0x44);
            CHECK(chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS] == 1);
            /* Test-only assumption: the system PLL auxiliary clock is now selected. */
            CHECK(rp2040_set_clock_selected(&chip, RP2040_CLOCK_SYS, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_UNMAPPED_READ);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a768));
            CHECK(chip.fault_instruction == 0x6863 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
            /* Apply the same test-only reserved-slot hypothesis as the earlier clock setup. */
            chip.cpu.registers[3] = 0;
            chip.cpu.registers[15] += 2;
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
            CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_UNMAPPED_WRITE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a76e));
            CHECK(chip.fault_instruction == 0x6060 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
            chip.cpu.registers[15] += 2;
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
            CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_UNMAPPED_WRITE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002a7cc));
            CHECK(chip.fault_instruction == 0x6066 && chip.fault_address == RP2040_CLOCKS_BASE + 0x4c);
            chip.cpu.registers[15] += 2;
            CHECK(rp2040_advance_ssi(&chip, 1) == RP2040_OK);
            CHECK(rp2040_advance_divider(&chip, 2) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x10027114));
            CHECK(chip.fault_instruction == 0x685b && chip.fault_address == RP2040_SIO_BASE + 0x04);
            CHECK(chip.cpu.registers[2] == 15 && chip.peripherals.gpio_ctrl[15] == 5 &&
                  chip.peripherals.pads_bank0[16] == 0x5a);
            /* Test-only input: pin 15 is high; other pin levels are synthetic. */
            CHECK(rp2040_set_gpio_inputs(&chip, 1u << 15) == RP2040_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_INPUT_UNAVAILABLE);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x10027114) && chip.cpu.registers[2] == 14);
            CHECK(chip.fault_instruction == 0x685b && chip.fault_address == RP2040_SIO_BASE + 0x04);
            /* Test-only input: pin 14 is low; other pin levels are synthetic. */
            CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
            CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
            status = RP2040_OK;
            for (i = 0; i < 10000000 && status == RP2040_OK; ++i) {
                status = rp2040_step(&chip);
                CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
            }
            CHECK(i < 10000000 && status == RP2040_WAITING_EVENT);
            CHECK(chip.cpu.registers[15] == UINT32_C(0x1002b282));
            CHECK(chip.fault_instruction == 0xbf20 && chip.peripherals.timer_armed == 8);
            CHECK(chip.peripherals.spi[0].dma_control == 3 && (chip.peripherals.spi_ctrl1[0] & 2u) != 0);
            CHECK(chip.peripherals.timer_alarm[3] != (uint32_t)chip.peripherals.timer_time);
            /* Test-only schedule: advance to the programmed alarm. */
            CHECK(rp2040_advance_time(&chip, (uint32_t)(chip.peripherals.timer_alarm[3] -
                                                        (uint32_t)chip.peripherals.timer_time)) == RP2040_OK);
            CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.active_exception == 19);
            status = RP2040_OK;
            /* Test-only schedule: one microsecond per instruction, not a timing model. */
            for (i = 0; i < 10000000 && status == RP2040_OK &&
                        chip.peripherals.spi[0].tx_count == 0; ++i) {
                status = rp2040_step(&chip);
                if (chip.peripherals.spi[0].tx_count == 0)
                    CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
                if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
                if (status == RP2040_OK) status = rp2040_advance_time(&chip, 1);
            }
            {
                static const uint8_t expected[] = {0x20, 0x00, 0x40, 0xa1, 0xa8};
                uint16_t output;
                unsigned frames = 0;
                thumby_display_status display_status = THUMBY_DISPLAY_OK;
                CHECK(i < 10000000 && status == RP2040_OK);
                CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_OK && output == 0x20);
                CHECK((chip.peripherals.gpio_sio_oe & UINT32_C(0x00130000)) == UINT32_C(0x00130000));
                CHECK((chip.peripherals.gpio_sio_out & UINT32_C(0x00130000)) == UINT32_C(0x00100000));
                /* Test-only response: assume zero, without modeling the receive pin. */
                for (i = 0; i < 1000000 && status == RP2040_OK &&
                            display_status == THUMBY_DISPLAY_OK; ++i) {
                    if (chip.peripherals.spi[0].tx_count != 0) {
                        CHECK(rp2040_spi_peek(&chip, 0, &output) == RP2040_OK);
                        if (frames < sizeof(expected)) CHECK(output == expected[frames]);
                        display_status = thumby_display_poll(&display, &chip, 0);
                        if (display_status != THUMBY_DISPLAY_OK) break;
                        ++frames;
                    } else {
                        CHECK(thumby_display_poll(&display, &chip, 0) == THUMBY_DISPLAY_OK);
                    }
                    status = rp2040_step(&chip);
                    if (status == RP2040_OK) status = rp2040_advance_ssi(&chip, 1);
                    if (status == RP2040_OK) status = rp2040_advance_divider(&chip, 2);
                    if (status == RP2040_OK) status = rp2040_advance_time(&chip, 1);
                }
                CHECK(status == RP2040_OK && frames >= sizeof(expected));
                CHECK(display_status == THUMBY_DISPLAY_UNSUPPORTED && display.rejected_frame == 0xad);
                CHECK(display.controller.multiplex == 39 && display.controller.segment_remap &&
                      display.controller.com_remap && display.controller.charge_pump == 0x14);
            }
        }
    }

    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_qspi_inputs(&chip, 0) == RP2040_OK);
    for (i = 0; i < 883; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[2] == 0 && chip.cpu.registers[15] == 0x24e4);

    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x1c, 0xb007c0d3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_WATCHDOG_BASE + 0x20, 0x12345678) == RP2040_OK);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    for (i = 0; i < 43; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[0] == 0xb007c0d3 && chip.cpu.registers[1] == 0x12345678);
    CHECK(chip.cpu.zero && chip.cpu.registers[15] == 0x120);
    for (i = 0; i < 3; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x130);

    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.peripherals.chip_reset_status = 0x01000000;
    for (i = 0; i < 24; ++i) {
        CHECK(rp2040_step(&chip) == RP2040_OK);
    }
    CHECK(chip.cpu.registers[15] == 0x30);
    CHECK(rp2040_read32(&chip, RP2040_VREG_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.fault_address == 0x30 && chip.fault_instruction == 0xbf30);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 6) {
        return test_bootrom(argv[1], argv[2], argv[3], argv[4], argv[5]);
    }
    if (argc != 1) {
        fprintf(stderr, "usage: %s [bootrom.bin firmware.uf2 TClogo.bin thumbyLogo.bin font5x7.bin]\n", argv[0]);
        return 1;
    }
    return test_thumby_lines() || test_thumby_framebuffer() || test_ssd1306_addressing() ||
           test_thumby_display_snapshot() || test_thumby_display_mapping() || test_reserved_handlers() || test_thumby_machine() || test_machine_display_path() ||
           test_thumby_button_gpio() || test_gpio_irq_events() || test_core1_dormant_reset() ||
           test_editor_flash_program() || test_dma_addresses() ||
           test_dma_interrupts() || test_dma_spi_bytes() ||
           test_firmware_uf2() ||
           test_reset_and_memory() || test_vector_table_offset() || test_interrupt_priorities() ||
           test_interrupt_pending() || test_interrupt_enable() || test_interrupt_mask() ||
           test_interrupt_entry_and_return() || test_data_memory_barrier() ||
           test_nested_interrupts() ||
           test_write_main_stack_pointer() ||
           test_load_store_and_flags() || test_subtract_with_carry() || test_add_with_carry() || test_multiply() ||
           test_register_lsl() || test_register_lsr() || test_register_asr() || test_register_ror() ||
           test_unsigned_extend_halfword() || test_signed_extend() || test_high_register_compare() ||
           test_cpu_events() ||
           test_branches_and_faults() || test_high_register_moves() || test_high_register_add() ||
           test_immediate_shifts() || test_peripheral_registers() ||
           test_branch_exchange() || test_reset_controller_and_pads() ||
           test_bit_clear() || test_load_multiple() || test_store_multiple() || test_compare_register() ||
           test_push_pop() || test_register_add_and_xor() || test_watchdog_scratch() ||
           test_watchdog_tick_configuration() || test_clock_resus_control() || test_xosc_configuration() ||
           test_rosc_random_input() ||
           test_clock_mux_configuration() || test_pll_configuration() || test_peripheral_clocks() ||
           test_sio_spinlocks() || test_sio_divider() ||
           test_qspi_registers_and_timer() || test_timer_alarms() || test_tst_register() ||
           test_qspi_inputs() || test_stack_pointer_adjustment() || test_bit_and() ||
           test_negate_and_address() || test_halfword_transfers() ||
           test_store_register_offset() || test_load_register_offset() || test_register_offset_halfword_and_signed_loads() ||
           test_xip_control() || test_usb_endpoint_registers() || test_usb_disconnected() || test_rtc_divider() ||
           test_pio_instruction_memory() || test_gpio_control() || test_spi_prescaler() ||
           test_thumby_display() || test_thumby_display_unselected_spi() || test_spi_exchange() ||
           test_ssi_registers() ||
           test_ssi_deselected_transfers() || test_ssi_flash_read() || test_ssi_flash_sector_erase() ||
           test_ssi_flash_page_program() ||
           test_ssi_automatic_transfers() ||
           test_ssi_quad_read() ||
           test_byte_transfers_immediate() || test_byte_transfers_register() ||
           test_unsigned_extend_byte() || test_reverse_bytes() || test_missing_thumb_opcodes() ||
           test_stack_relative_transfers() ||
           test_small_immediate_and_or();
}
