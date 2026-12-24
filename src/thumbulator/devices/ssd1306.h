// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_SSD1306_H
#define THUMBULATOR_SSD1306_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SSD1306_OK,
    SSD1306_INVALID_ARGUMENT,
    SSD1306_UNSUPPORTED
} ssd1306_status;

typedef struct {
    uint8_t ram[8][128];
    bool ram_valid[8][128];
    uint8_t column_start, column_end, column;
    uint8_t page_start, page_end, page;
    uint8_t addressing_mode;
    uint8_t command, argument, arguments_remaining;
    uint8_t start_line, display_offset, multiplex, contrast;
    uint8_t clock, precharge, com_pins, vcomh, charge_pump;
    uint8_t ssd1315_iref;
    bool ssd1315_iref_enabled, experimental_short_multiplex, experimental_grayscale_nop;
    bool segment_remap, com_remap, entire_display_on, inverse, display_on;
} ssd1306;

/* Reset invalidates RAM contents, which are not specified by the model. */
ssd1306_status ssd1306_reset(ssd1306 *display);
ssd1306_status ssd1306_write(ssd1306 *display, bool data, uint8_t value);

#endif
