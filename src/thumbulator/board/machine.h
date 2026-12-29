// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_MACHINE_H
#define THUMBULATOR_THUMBY_MACHINE_H

#include "display.h"
#include "buttons.h"
#include "clock_time.h"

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
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    uint64_t cpu_steps;
    uint64_t core1_steps;
    uint64_t cpu_instructions;
    uint64_t core1_instructions;
    uint64_t waiting_steps;
    uint64_t clock_advances;
    uint64_t ssi_advances;
    uint64_t divider_advances;
    uint64_t pwm_advances;
    uint64_t timer_advances;
    uint64_t dma_advances;
    uint64_t display_polls;
    uint64_t display_poll_idle;
    uint64_t opcode_branch;
    uint64_t opcode_memory;
    uint64_t opcode_arithmetic;
    uint64_t opcode_shift;
    uint64_t opcode_logic;
    uint64_t opcode_special;
    uint64_t opcode_unknown;
    uint64_t display_snapshots;
    uint64_t display_exposure_samples;
    uint64_t audio_samples;
    uint64_t audio_active_samples;
    uint64_t pwm_samples;
    uint64_t retro_run_frames;
    uint64_t retro_run_cpu_steps;
    uint64_t retro_run_elapsed_ns;
    uint64_t retro_run_max_ns;
#endif
} thumby_machine_performance;

typedef struct {
    rp2040 chip;
    thumby_display display;
    rp2040_status cpu_status;
    thumby_display_status display_status;
    rp2040_status clock_status;
    uint32_t gpio_levels;
    bool gpio_configured;
    bool core1_pending;
    bool core0_waiting;
    unsigned fault_core;
    bool initialized;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    thumby_machine_performance performance;
#endif
    uint64_t clock_cycles_per_step;
    uint32_t clock_cache_ctrl[2];
    uint32_t clock_cache_div[2];
    uint32_t clock_cache_selected[2];
    bool clock_cache_selected_configured[2];
    bool clock_cache_valid;
    uint64_t clock_cache_revision;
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
/* Configure RP2040/multicore and Thumby board state shared by every firmware. */
thumby_machine_status thumby_machine_configure_board(thumby_machine *machine);
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
void thumby_machine_reset_performance(thumby_machine *machine);
thumby_machine_performance thumby_machine_get_performance(const thumby_machine *machine);
#endif
/* Apply compatibility behavior only for the pinned boot ROM and editor firmware.
 * Universal board behavior is configured automatically by thumby_machine_init. */
thumby_machine_status thumby_machine_configure_pinned_editor(thumby_machine *machine);
/* Execute one step per enabled CPU, then service one display transfer, including
 * when all CPUs wait. The caller supplies the SPI input;
 * clocks are not advanced; configured GPIO levels are reapplied. */
thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input);
/* Advance the supplied actual clock cycles and elapsed timer microseconds.
 * This does not derive elapsed time from the system clock. */
thumby_machine_status thumby_machine_advance_clocks(thumby_machine *machine,
                                                    const thumby_machine_timing *elapsed);
/* Reference time scheduler state. Persist all fields with the machine state. */
typedef struct {
    thumby_clock_time fractional;
    uint64_t ahead_microseconds;
    uint8_t core_stall[2];
    /* Remainder for distributing 48 kHz samples over integer microseconds. */
    uint32_t audio_sample_phase;
} thumby_machine_time;

/* Return the next integer-microsecond interval for a 48 kHz sample while
 * preserving the exact long-term sample rate (a repeating 20/21 us pattern). */
uint32_t thumby_machine_next_audio_sample_us(thumby_machine_time *time);

/* Experimental reference scheduler, not yet used by libretro. Advance shared
 * time and peripherals once per system cycle, even when both cores wait.
 * Common instruction base costs are approximated with independent stalls per
 * core. Memory effects occur when an instruction issues, not on each bus
 * transfer; contention, wait states and exception timing are not modeled.
 * One instruction may cross the deadline; ahead_microseconds carries any
 * whole-microsecond overshoot into the next call. */
thumby_machine_status thumby_machine_run_for_us(thumby_machine *machine,
                                                thumby_machine_time *time,
                                                uint64_t microseconds, uint16_t spi_input,
                                                uint64_t *cycles);
/* Experimental cycle-budgeted path; not yet used by libretro. It shares the
 * reference scheduler's state and falls back when a batch is not safe. */
thumby_machine_status thumby_machine_run_for_us_budgeted(thumby_machine *machine,
                                                         thumby_machine_time *time,
                                                         uint64_t microseconds, uint16_t spi_input,
                                                         uint64_t *cycles);
/* Advance SSI, divider, timer, and approximate DMA using CLK_SYS-scaled cycles.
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
/* Save-state format: a fixed-size, versioned machine checkpoint (currently version 2).
 * External flash backing is included; boot ROM, flash identity and architecture
 * metadata are validated before a restore can commit. */
size_t thumby_machine_save_size(const thumby_machine *machine);
thumby_machine_status thumby_machine_save(const thumby_machine *machine,
                                         uint8_t *data, size_t size);
thumby_machine_status thumby_machine_load(thumby_machine *machine,
                                         const uint8_t *data, size_t size);

#endif
