// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display.h"

#include <string.h>

enum { DISPLAY_CS = 16, DISPLAY_DC = 17, DISPLAY_SCK = 18,
       DISPLAY_MOSI = 19, DISPLAY_RESET = 20 };

static bool sio_output(const rp2040 *chip, unsigned pin, bool *level)
{
    uint32_t mask = UINT32_C(1) << pin;
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0)) != 0 ||
        chip->peripherals.gpio_ctrl[pin] != 5 ||
        (chip->peripherals.pads_bank0[pin + 1] & 0x80u) != 0 ||
        (chip->peripherals.gpio_sio_oe & mask) == 0) return false;
    *level = (chip->peripherals.gpio_sio_out & mask) != 0;
    return true;
}

static bool spi_output(const rp2040 *chip, unsigned pin)
{
    return chip->peripherals.gpio_ctrl[pin] == 1 &&
           (chip->peripherals.pads_bank0[pin + 1] & 0x80u) == 0;
}

thumby_display_status thumby_display_init(thumby_display *display)
{
    if (display == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    display->reset_asserted = false;
    display->experimental_ssd1315_iref = false;
    display->experimental_short_multiplex = false;
    display->experimental_grayscale_nop = false;
    display->short_multiplex_seen = false;
    display->spi_status = RP2040_OK;
    display->rejected_frame = 0;
    display->snapshot_valid = false;
    display->snapshot_revision = 0;
    display->cached_snapshot_revision = 0;
    display->cached_controller_valid = false;
    display->cached_controller_valid = false;
    return ssd1306_reset(&display->controller) == SSD1306_OK ?
           THUMBY_DISPLAY_OK : THUMBY_DISPLAY_INVALID_ARGUMENT;
}

thumby_display_status thumby_display_set_experimental_ssd1315_iref(thumby_display *display, bool enabled)
{
    if (display == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    if (display->controller.arguments_remaining != 0) return THUMBY_DISPLAY_UNSUPPORTED;
    display->experimental_ssd1315_iref = enabled;
    display->controller.ssd1315_iref_enabled = enabled;
    return THUMBY_DISPLAY_OK;
}

thumby_display_status thumby_display_set_experimental_short_multiplex(thumby_display *display, bool enabled)
{
    if (display == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    if (display->controller.arguments_remaining != 0 ||
        (!enabled && display->controller.multiplex < 15)) return THUMBY_DISPLAY_UNSUPPORTED;
    display->experimental_short_multiplex = enabled;
    display->controller.experimental_short_multiplex = enabled;
    return THUMBY_DISPLAY_OK;
}

thumby_display_status thumby_display_set_experimental_grayscale_nop(thumby_display *display, bool enabled)
{
    if (display == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    if (display->controller.arguments_remaining != 0) return THUMBY_DISPLAY_UNSUPPORTED;
    display->experimental_grayscale_nop = enabled;
    display->controller.experimental_grayscale_nop = enabled;
    return THUMBY_DISPLAY_OK;
}

thumby_display_status thumby_display_poll(thumby_display *display, rp2040 *chip,
                                         uint16_t spi_input)
{
    bool reset, cs, dc;
    bool reset_known;
    uint16_t frame;
    if (display == NULL || chip == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    if (chip->peripherals.spi[0].tx_count == 0) return THUMBY_DISPLAY_OK;
    reset_known = sio_output(chip, DISPLAY_RESET, &reset);
    if (reset_known && !reset) {
        if (!display->reset_asserted) {
            if (ssd1306_reset(&display->controller) != SSD1306_OK) return THUMBY_DISPLAY_INVALID_ARGUMENT;
            display->controller.ssd1315_iref_enabled = display->experimental_ssd1315_iref;
            display->controller.experimental_short_multiplex = display->experimental_short_multiplex;
            display->controller.experimental_grayscale_nop = display->experimental_grayscale_nop;
            ++display->snapshot_revision;
            display->snapshot_valid = false;
        }
        display->reset_asserted = true;
    } else {
        display->reset_asserted = false;
    }
    display->spi_status = rp2040_spi_peek(chip, 0, &frame);
    if (display->spi_status != RP2040_OK) return THUMBY_DISPLAY_SPI_ERROR;
    if (!reset_known) return THUMBY_DISPLAY_INPUT_UNAVAILABLE;
    if (reset && !sio_output(chip, DISPLAY_CS, &cs)) return THUMBY_DISPLAY_INPUT_UNAVAILABLE;
    if (reset && !cs) {
        if (!sio_output(chip, DISPLAY_DC, &dc) ||
            !spi_output(chip, DISPLAY_SCK) || !spi_output(chip, DISPLAY_MOSI))
            return THUMBY_DISPLAY_INPUT_UNAVAILABLE;
        if ((chip->peripherals.spi_ctrl0[0] & 0xffu) != 7u)
            return THUMBY_DISPLAY_UNSUPPORTED;
        if (ssd1306_write(&display->controller, dc, (uint8_t)frame) != SSD1306_OK) {
            display->rejected_frame = frame;
            return THUMBY_DISPLAY_UNSUPPORTED;
        }
        ++display->snapshot_revision;
        display->snapshot_valid = false;
        if (display->controller.experimental_short_multiplex &&
            display->controller.multiplex < 15 && display->controller.display_on)
            display->short_multiplex_seen = true;
    }
    display->spi_status = rp2040_spi_exchange(chip, 0, spi_input);
    return display->spi_status == RP2040_OK ? THUMBY_DISPLAY_OK : THUMBY_DISPLAY_SPI_ERROR;
}

thumby_display_status thumby_display_snapshot(thumby_display *display, thumby_framebuffer *frame)
{
    thumby_framebuffer result;
    const ssd1306 *controller;
    unsigned page, column;
    if (display == NULL || frame == NULL) return THUMBY_DISPLAY_INVALID_ARGUMENT;
    controller = &display->controller;
    if (display->snapshot_valid &&
        display->cached_controller_valid &&
        memcmp(&display->cached_controller, controller, sizeof(display->cached_controller)) == 0) {
        *frame = display->snapshot_frame;
        return THUMBY_DISPLAY_OK;
    }
    thumby_framebuffer_fill(&result, 0);
    if (!controller->display_on) {
        thumby_framebuffer_fill(&result, 0);
    } else {
        if (controller->com_pins != 0x12)
            return THUMBY_DISPLAY_UNSUPPORTED;
        if (controller->multiplex < 15) {
            unsigned y;
            if (!controller->experimental_short_multiplex || !controller->com_remap)
                return THUMBY_DISPLAY_UNSUPPORTED;
            for (y = 0; y < THUMBY_HEIGHT; ++y) {
                unsigned com = THUMBY_HEIGHT - 1 - y;
                unsigned index = (com + 64u - controller->display_offset) & 63u;
                if (index <= controller->multiplex) return THUMBY_DISPLAY_UNSUPPORTED;
            }
            thumby_framebuffer_fill(&result, 0);
            *frame = result;
            display->snapshot_frame = result;
            display->cached_snapshot_revision = display->snapshot_revision;
            display->snapshot_valid = true;
            display->cached_controller = display->controller;
            display->cached_controller_valid = true;
            return THUMBY_DISPLAY_OK;
        }
        if (controller->multiplex != THUMBY_HEIGHT - 1 || controller->start_line != 0 ||
            controller->display_offset != 0 || !controller->com_remap) {
            unsigned y;
            thumby_framebuffer_fill(&result, 0);
            for (y = 0; y < THUMBY_HEIGHT; ++y) {
                unsigned com = THUMBY_HEIGHT - 1 - y;
                unsigned row;
                if (controller->com_remap) {
                    unsigned index = (com + 64u - controller->display_offset) & 63u;
                    if (index > controller->multiplex) continue;
                    row = controller->multiplex - index;
                } else {
                    row = (com + controller->display_offset) & 63u;
                    if (row > controller->multiplex) continue;
                }
                row = (row + controller->start_line) & 63u;
                for (column = 0; column < THUMBY_WIDTH; ++column) {
                    bool lit = true;
                    unsigned ram_column = controller->segment_remap ? column + 28 :
                                          99 - column;
                    if (!controller->entire_display_on) {
                        if (!controller->ram_valid[row / 8][ram_column])
                            return THUMBY_DISPLAY_INPUT_UNAVAILABLE;
                        lit = ((controller->ram[row / 8][ram_column] >> (row % 8)) & 1u) != 0;
                        if (controller->inverse) lit = !lit;
                    }
                    if (lit) result.pixels[(y / 8) * THUMBY_WIDTH + column] |= (uint8_t)(1u << (y % 8));
                }
            }
            *frame = result;
            display->snapshot_frame = result;
            display->cached_snapshot_revision = display->snapshot_revision;
            display->snapshot_valid = true;
            display->cached_controller = display->controller;
            display->cached_controller_valid = true;
            return THUMBY_DISPLAY_OK;
        }
        for (page = 0; page < THUMBY_HEIGHT / 8; ++page) {
            for (column = 0; column < THUMBY_WIDTH; ++column) {
                uint8_t value = UINT8_MAX;
                unsigned ram_column = controller->segment_remap ? column + 28 :
                                      99 - column;
                if (!controller->entire_display_on) {
                    if (!controller->ram_valid[page][ram_column]) return THUMBY_DISPLAY_INPUT_UNAVAILABLE;
                    value = controller->ram[page][ram_column];
                    if (controller->inverse) value = (uint8_t)~value;
                }
                result.pixels[page * THUMBY_WIDTH + column] = value;
            }
        }
    }
    *frame = result;
    display->snapshot_frame = result;
    display->cached_snapshot_revision = display->snapshot_revision;
    display->snapshot_valid = true;
    display->cached_controller = display->controller;
    display->cached_controller_valid = true;
    return THUMBY_DISPLAY_OK;
}
