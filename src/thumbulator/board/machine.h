// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_MACHINE_H
#define THUMBULATOR_THUMBY_MACHINE_H

#include "display.h"
#include "buttons.h"

typedef enum {
    THUMBY_MACHINE_OK,
    THUMBY_MACHINE_INVALID_ARGUMENT,
    THUMBY_MACHINE_WAITING,
    THUMBY_MACHINE_CPU_ERROR,
    THUMBY_MACHINE_DISPLAY_ERROR,
    THUMBY_MACHINE_CLOCK_ERROR
} thumby_machine_status;

typedef struct {
    uint64_t ssi_cycles;
    uint64_t system_cycles;
    uint64_t timer_microseconds;
} thumby_machine_timing;

typedef struct {
    rp2040 chip;
    thumby_display display;
    rp2040_status cpu_status;
    thumby_display_status display_status;
    rp2040_status clock_status;
    uint32_t gpio_levels;
    bool gpio_configured;
    bool experimental_dma;
    bool experimental_clock_mux;
    bool core1_pending;
    bool core0_waiting;
    unsigned fault_core;
    bool initialized;
} thumby_machine;

/* The decoded flash image is borrowed and must outlive the machine. Failed
 * initialization leaves the machine unusable. */
thumby_machine_status thumby_machine_init(thumby_machine *machine,
                                         const uint8_t *bootrom, size_t bootrom_size,
                                         const uint8_t *flash, size_t flash_size);
/* Set active-low buttons and caller-supplied physical levels for other GPIOs.
 * The supplied levels persist across steps until changed. */
thumby_machine_status thumby_machine_set_buttons(thumby_machine *machine, uint32_t buttons,
                                                uint32_t other_gpio_levels);
/* Opt in to FIFO-readiness-based SPI DMA scheduling, not cycle-accurate DREQ. */
thumby_machine_status thumby_machine_set_experimental_dma(thumby_machine *machine, bool enabled);
/* Opt in to immediate clock mux selection without checking source readiness. */
thumby_machine_status thumby_machine_set_experimental_clock_mux(thumby_machine *machine, bool enabled);
/* Execute one step per enabled CPU, then service one display transfer, including
 * when all CPUs wait. The caller supplies the SPI input;
 * clocks are not advanced; configured GPIO levels are reapplied. */
thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input);
/* Advance SSI, divider, timer, optional approximate DMA, then clock muxes.
 * On failure, earlier components may already have advanced. */
thumby_machine_status thumby_machine_advance(thumby_machine *machine, const thumby_machine_timing *timing);
/* Run at most budget CPU steps, advancing the supplied clocks after each
 * successful step. completed includes a step followed by a display or clock
 * error, but not a waiting or failed CPU step, including a display error while
 * waiting. Clock ratios are caller policy,
 * not a cycle-accurate CPU model. */
thumby_machine_status thumby_machine_run(thumby_machine *machine, size_t budget,
                                         uint16_t spi_input, const thumby_machine_timing *timing,
                                         size_t *completed);

#endif
