// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_DISPLAY_H
#define THUMBULATOR_THUMBY_DISPLAY_H

#include "rp2040.h"
#include "ssd1306.h"
#include "framebuffer.h"

typedef enum {
    THUMBY_DISPLAY_OK,
    THUMBY_DISPLAY_INVALID_ARGUMENT,
    THUMBY_DISPLAY_INPUT_UNAVAILABLE,
    THUMBY_DISPLAY_UNSUPPORTED,
    THUMBY_DISPLAY_SPI_ERROR
} thumby_display_status;

typedef struct {
    ssd1306 controller;
    bool reset_asserted;
    bool experimental_ssd1315_iref;
    bool experimental_short_multiplex;
    bool experimental_grayscale_nop;
    bool short_multiplex_seen;
    rp2040_status spi_status;
    uint16_t rejected_frame;
    thumby_framebuffer snapshot_frame;
    uint64_t snapshot_revision;
    uint64_t cached_snapshot_revision;
    bool snapshot_valid;
    ssd1306 cached_controller;
    bool cached_controller_valid;
} thumby_display;

thumby_display_status thumby_display_init(thumby_display *display);
/* Opt in to the SSD1315 IREF command; the fitted controller is unverified.
 * The analog effect on brightness is not modeled. */
thumby_display_status thumby_display_set_experimental_ssd1315_iref(thumby_display *display, bool enabled);
/* Allow undocumented multiplex values. Snapshot approximates offscreen
 * parked COMs as black; other short-multiplex mappings remain unsupported. */
thumby_display_status thumby_display_set_experimental_short_multiplex(thumby_display *display, bool enabled);
/* Opt in to the grayscale library's undocumented 0x3e padding command. */
thumby_display_status thumby_display_set_experimental_grayscale_nop(thumby_display *display, bool enabled);
/* Call after every CPU step, including while reset changes; complete at most
 * one queued SPI0 frame with caller-supplied, externally determined input. */
thumby_display_status thumby_display_poll(thumby_display *display, rp2040 *chip,
                                         uint16_t spi_input);
/* Capture a static 72x40 panel mapping. Unsupported configurations and
 * unknown visible RAM leave the destination unchanged. No scan timing or
 * analog intensity is modeled. */
thumby_display_status thumby_display_snapshot(thumby_display *display, thumby_framebuffer *frame);

#endif
