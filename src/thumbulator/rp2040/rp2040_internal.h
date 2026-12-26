// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_INTERNAL_H
#define THUMBULATOR_RP2040_INTERNAL_H

#include "rp2040.h"

enum {
    REG_SP = 13,
    REG_LR = 14,
    REG_PC = 15
};

rp2040_status rp2040_fault(rp2040 *chip, rp2040_status status, uint32_t address);
uint32_t rp2040_atomic_write_value(uint32_t current, uint32_t value, uint32_t address);
rp2040_status rp2040_read8(rp2040 *chip, uint32_t address, uint8_t *value);
rp2040_status rp2040_write8(rp2040 *chip, uint32_t address, uint8_t value);
rp2040_status rp2040_read16(rp2040 *chip, uint32_t address, uint16_t *value);
rp2040_status rp2040_write16(rp2040 *chip, uint32_t address, uint16_t value);
rp2040_status rp2040_qspi_input(rp2040 *chip, unsigned pin, uint32_t address, bool *level);
void rp2040_flash_deselect(rp2040 *chip);
void rp2040_flash_qspi_changed(rp2040 *chip);
rp2040_status rp2040_flash_transfer(rp2040 *chip, uint8_t output, bool quad_high, uint8_t *input, bool *driven);
rp2040_status rp2040_flash_quad_read(rp2040 *chip, uint32_t address_mode, uint32_t *value);
rp2040_status rp2040_editor_flash_program(rp2040 *chip);

/* The SSI configuration is validated on the first read after invalidation. */
rp2040_status rp2040_xip_read_uncached(rp2040 *chip, uint32_t address, size_t size,
                                       const uint8_t **bytes);
static inline rp2040_status rp2040_xip_read(rp2040 *chip, uint32_t address, size_t size,
                                           const uint8_t **bytes)
{
    uint32_t offset = address - RP2040_XIP_BASE;
    if (chip->flash.xip_read_ready &&
        offset < RP2040_FLASH_SIZE && size <= RP2040_FLASH_SIZE - offset) {
        *bytes = chip->flash.image + offset;
        return RP2040_OK;
    }
    return rp2040_xip_read_uncached(chip, address, size, bytes);
}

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
rp2040_status rp2040_service_interrupt(rp2040 *chip, bool *taken);
rp2040_status rp2040_enter_exception(rp2040 *chip, unsigned exception, uint32_t return_pc);
bool rp2040_timer_alarm_near(const rp2040 *chip, uint64_t ticks);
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
