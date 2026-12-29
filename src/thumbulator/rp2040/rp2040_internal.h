// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_INTERNAL_H
#define THUMBULATOR_RP2040_INTERNAL_H

#include "rp2040_memory.h"

enum {
    REG_SP = 13,
    REG_LR = 14,
    REG_PC = 15
};

rp2040_status rp2040_fault(rp2040 *chip, rp2040_status status, uint32_t address);
uint32_t rp2040_atomic_write_value(uint32_t current, uint32_t value, uint32_t address);
rp2040_status rp2040_qspi_input(rp2040 *chip, unsigned pin, uint32_t address, bool *level);
void rp2040_flash_deselect(rp2040 *chip);
void rp2040_flash_qspi_changed(rp2040 *chip);
rp2040_status rp2040_flash_transfer(rp2040 *chip, uint8_t output, bool quad_high, uint8_t *input, bool *driven);
rp2040_status rp2040_flash_quad_read(rp2040 *chip, uint32_t address_mode, uint32_t *value);
rp2040_status rp2040_editor_flash_program(rp2040 *chip);

void rp2040_ssi_reset(rp2040 *chip);
rp2040_status rp2040_ssi_read32(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_ssi_write32(rp2040 *chip, uint32_t address, uint32_t value);
void rp2040_divider_reset(rp2040 *chip);
rp2040_status rp2040_divider_read32(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_divider_write32(rp2040 *chip, uint32_t address, uint32_t value);
void rp2040_pio_reset(rp2040 *chip, unsigned pio);
rp2040_status rp2040_pio_write_instruction(rp2040 *chip, uint32_t address, uint32_t value);
void rp2040_gpio_reset(rp2040 *chip);
rp2040_status rp2040_gpio_irq_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_gpio_irq_write(rp2040 *chip, uint32_t address, uint32_t value);
void rp2040_gpio_irq_update(rp2040 *chip);
void rp2040_gpio_irq_repend(rp2040 *chip, unsigned core);
void rp2040_gpio_sio_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_gpio_sio_read_inputs(rp2040 *chip, uint32_t *value);
void rp2040_spi_reset(rp2040 *chip, unsigned spi);
void rp2040_dma_reset(rp2040 *chip);
void rp2040_pwm_reset(rp2040 *chip);
rp2040_status rp2040_pwm_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_pwm_write(rp2040 *chip, uint32_t address, uint32_t value);
uint32_t *rp2040_dma_address_register(rp2040 *chip, uint32_t address);
rp2040_status rp2040_dma_count_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_dma_count_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_dma_address_trigger_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_dma_control_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_dma_control_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_dma_trigger_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_dma_trigger_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_dma_abort(rp2040 *chip, uint32_t address, uint32_t value);
static inline uint32_t rp2040_dma_active_irqs(const rp2040 *chip, unsigned irq)
{
    return (chip->peripherals.dma_interrupt_raw & chip->peripherals.dma_interrupt_enable[irq]) |
           chip->peripherals.dma_interrupt_force[irq];
}
void rp2040_dma_update_irq(rp2040 *chip);
rp2040_status rp2040_dma_irq_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_dma_irq_write(rp2040 *chip, uint32_t address, uint32_t value);
uint32_t *rp2040_spi_register(rp2040 *chip, uint32_t address, uint32_t *mask);
rp2040_status rp2040_spi_fifo_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_spi_fifo_write(rp2040 *chip, uint32_t address, uint32_t value);
rp2040_status rp2040_spi_clear_interrupt(rp2040 *chip, uint32_t address, uint32_t value);
bool rp2040_spi_can_enable(const rp2040 *chip, unsigned spi, uint32_t ctrl1);
void rp2040_timer_advance(rp2040 *chip, uint64_t ticks);
static inline uint32_t rp2040_timer_active_irqs(const rp2040 *chip)
{
    return (chip->peripherals.timer_interrupt_raw & chip->peripherals.timer_interrupt_enable) |
           chip->peripherals.timer_interrupt_force;
}
void rp2040_timer_update_irq(rp2040 *chip);
rp2040_status rp2040_timer_read(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_timer_write(rp2040 *chip, uint32_t address, uint32_t value);
/* BL encodes the two high displacement bits relative to the sign bit. */
static inline uint32_t rp2040_bl_target(uint32_t pc, uint16_t first, uint16_t second)
{
    unsigned sign = (first >> 10) & 1u;
    unsigned j1 = (second >> 13) & 1u;
    unsigned j2 = (second >> 11) & 1u;
    uint32_t encoded = (sign << 24) | ((~(j1 ^ sign) & 1u) << 23) |
                       ((~(j2 ^ sign) & 1u) << 22) | ((first & 0x3ffu) << 12) |
                       ((second & 0x7ffu) << 1);
    int32_t offset = (int32_t)(encoded & 0xffffffu) - (int32_t)(encoded & 0x1000000u);
    return pc + 4 + (uint32_t)offset;
}

/* Caller guarantees no intervening peripheral work within the budget. */
rp2040_status rp2040_step_batch(rp2040 *chip, size_t limit, size_t *steps);
/* Single core-0 step with the reference timing model; no guest state is added. */
rp2040_status rp2040_step_timed(rp2040 *chip, unsigned *cycles);
/* Interpreter batch for the time scheduler. Caller must exclude concurrent
 * cores, observable peripheral events, and pending interrupts for the budget. */
rp2040_status rp2040_step_budgeted(rp2040 *chip, size_t limit, uint64_t *cycles, unsigned *stall);
rp2040_status rp2040_service_interrupt(rp2040 *chip, bool *taken);
rp2040_status rp2040_enter_exception(rp2040 *chip, unsigned exception, uint32_t return_pc);
void rp2040_timer_refresh_deadline(rp2040 *chip);
static inline bool rp2040_timer_alarm_near(const rp2040 *chip, uint64_t ticks)
{
    uint32_t distance = chip->peripherals.timer_next_alarm - (uint32_t)chip->peripherals.timer_time;
    return chip->peripherals.timer_armed != 0 &&
           ticks >= (distance != 0 ? distance : UINT64_C(1) << 32);
}
void rp2040_pend_interrupts(rp2040_cpu *cpu, uint32_t interrupts);
static inline bool rp2040_other_core_running(const rp2040 *chip)
{
    return chip->experimental_multicore &&
           (chip->active_core == 1 || (chip->peripherals.psm_force_off & 0x10000u) == 0);
}
static inline bool rp2040_core1_running(const rp2040 *chip)
{
    return chip->experimental_multicore &&
           (chip->peripherals.psm_force_off & 0x10000u) == 0;
}
rp2040_status rp2040_exception_return(rp2040 *chip, uint32_t sp);
void rp2040_intercore_update_irq(rp2040 *chip);

#endif
