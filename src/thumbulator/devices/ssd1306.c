// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ssd1306.h"

#include <string.h>

ssd1306_status ssd1306_reset(ssd1306 *display)
{
    if (display == NULL) return SSD1306_INVALID_ARGUMENT;
    memset(display, 0, sizeof(*display));
    display->column_end = 127;
    display->page_end = 7;
    display->addressing_mode = 2;
    display->multiplex = 63;
    display->contrast = 0x7f;
    display->clock = 0x80;
    display->precharge = 0x22;
    display->com_pins = 0x12;
    display->vcomh = 0x20;
    display->charge_pump = 0x10;
    return SSD1306_OK;
}

static void advance_address(ssd1306 *display)
{
    if (display->addressing_mode == 1) {
        if (display->page < display->page_end) {
            ++display->page;
        } else {
            display->page = display->page_start;
            display->column = display->column < display->column_end ?
                              display->column + 1 : display->column_start;
        }
    } else if (display->column < display->column_end) {
        ++display->column;
    } else {
        display->column = display->column_start;
        if (display->addressing_mode == 0) {
            display->page = display->page < display->page_end ?
                            display->page + 1 : display->page_start;
        }
    }
}

static ssd1306_status argument(ssd1306 *display, uint8_t value)
{
    if (display->arguments_remaining == 2) {
        if ((display->command == 0x21 && value > 127) ||
            (display->command == 0x22 && value > 7)) return SSD1306_UNSUPPORTED;
        display->argument = value;
        --display->arguments_remaining;
        return SSD1306_OK;
    }
    switch (display->command) {
    case 0x20:
        if (value > 2) return SSD1306_UNSUPPORTED;
        display->addressing_mode = value;
        break;
    case 0x21:
        if (value > 127 || value < display->argument) return SSD1306_UNSUPPORTED;
        display->column_start = display->column = display->argument;
        display->column_end = value;
        break;
    case 0x22:
        if (value > 7 || value < display->argument) return SSD1306_UNSUPPORTED;
        display->page_start = display->page = display->argument;
        display->page_end = value;
        break;
    case 0x81: display->contrast = value; break;
    case 0x8d:
        if (value != 0x10 && value != 0x14) return SSD1306_UNSUPPORTED;
        display->charge_pump = value;
        break;
    case 0xa8:
        if (value > 63 || (value < 15 && !display->experimental_short_multiplex))
            return SSD1306_UNSUPPORTED;
        display->multiplex = value;
        break;
    case 0xad:
        if ((value & 0xcfu) != 0) return SSD1306_UNSUPPORTED;
        display->ssd1315_iref = value;
        break;
    case 0xd3:
        if (value > 63) return SSD1306_UNSUPPORTED;
        display->display_offset = value;
        break;
    case 0xd5: display->clock = value; break;
    case 0xd9:
        if ((value & 15u) == 0 || (value >> 4) == 0) return SSD1306_UNSUPPORTED;
        display->precharge = value;
        break;
    case 0xda:
        if ((value & 0xcfu) != 0x02u) return SSD1306_UNSUPPORTED;
        display->com_pins = value;
        break;
    case 0xdb:
        if (value != 0 && value != 0x20 && value != 0x30) return SSD1306_UNSUPPORTED;
        display->vcomh = value;
        break;
    default: return SSD1306_UNSUPPORTED;
    }
    display->arguments_remaining = 0;
    return SSD1306_OK;
}

ssd1306_status ssd1306_write(ssd1306 *display, bool data, uint8_t value)
{
    if (display == NULL) return SSD1306_INVALID_ARGUMENT;
    if (data) {
        if (display->arguments_remaining != 0) return SSD1306_UNSUPPORTED;
        display->ram[display->page][display->column] = value;
        display->ram_valid[display->page][display->column] = true;
        advance_address(display);
        return SSD1306_OK;
    }
    if (display->arguments_remaining != 0) return argument(display, value);
    if (value >= 0x40 && value <= 0x7f) {
        display->start_line = value & 0x3f;
    } else if (display->addressing_mode == 2 && value <= 0x0f) {
        display->column = (display->column & 0x70u) | value;
    } else if (display->addressing_mode == 2 && value >= 0x10 && value <= 0x17) {
        display->column = (display->column & 0x0fu) | ((value & 7u) << 4);
    } else if (display->addressing_mode == 2 && value >= 0xb0 && value <= 0xb7) {
        display->page = value & 7u;
    } else {
        switch (value) {
        case 0x20: case 0x81: case 0x8d: case 0xa8: case 0xd3:
        case 0xd5: case 0xd9: case 0xda: case 0xdb:
            display->command = value;
            display->arguments_remaining = 1;
            break;
        case 0xad:
            if (!display->ssd1315_iref_enabled) return SSD1306_UNSUPPORTED;
            display->command = value;
            display->arguments_remaining = 1;
            break;
        case 0x21: case 0x22:
            if (display->addressing_mode == 2) return SSD1306_UNSUPPORTED;
            display->command = value;
            display->arguments_remaining = 2;
            break;
        case 0xa0: case 0xa1: display->segment_remap = (value & 1u) != 0; break;
        case 0xa4: case 0xa5: display->entire_display_on = (value & 1u) != 0; break;
        case 0xa6: case 0xa7: display->inverse = (value & 1u) != 0; break;
        case 0xae: case 0xaf: display->display_on = (value & 1u) != 0; break;
        case 0xc0: case 0xc8: display->com_remap = (value & 8u) != 0; break;
        case 0x3e:
            if (!display->experimental_grayscale_nop || display->addressing_mode != 0)
                return SSD1306_UNSUPPORTED;
            break;
        case 0xe3: break;
        default: return SSD1306_UNSUPPORTED;
        }
    }
    return SSD1306_OK;
}
