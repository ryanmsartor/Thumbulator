// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"
#include "jit.h"

#include <string.h>

rp2040_status rp2040_fault(rp2040 *chip, rp2040_status status, uint32_t address)
{
    chip->fault_address = address;
    return status;
}

static rp2040_status reset_core1_cpu(rp2040 *chip, rp2040_cpu *cpu)
{
    uint32_t sp, vector;
    rp2040_status status = rp2040_read32(chip, 0, &sp);
    if (status != RP2040_OK) return status;
    status = rp2040_read32(chip, 4, &vector);
    if (status != RP2040_OK) return status;
    if ((vector & 1u) == 0) return rp2040_fault(chip, RP2040_INVALID_RESET_VECTOR, 4);
    memset(cpu, 0, sizeof(*cpu));
    cpu->registers[REG_SP] = sp & ~UINT32_C(3);
    cpu->registers[REG_PC] = vector & ~UINT32_C(1);
    return RP2040_OK;
}

rp2040_status rp2040_qspi_input(rp2040 *chip, unsigned pin, uint32_t address, bool *level)
{
    static const unsigned pad_index[6] = {1, 6, 2, 3, 4, 5};
    unsigned override = (chip->peripherals.io_qspi_ctrl[pin] >> 16) & 3u;
    *level = false;
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (override < 2 && (chip->peripherals.pads_qspi[pad_index[pin]] & 0x40u) != 0) {
        if (!chip->qspi_inputs_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *level = (chip->qspi_input_levels & (1u << pin)) != 0;
    }
    if (override == 1) {
        *level = !*level;
    } else if (override >= 2) {
        *level = override == 3;
    }
    return RP2040_OK;
}

static rp2040_status read_qspi_inputs(rp2040 *chip, uint32_t *value)
{
    uint32_t result = 0;
    unsigned i;
    for (i = 0; i < 6; ++i) {
        bool level = false;
        rp2040_status status = rp2040_qspi_input(chip, i, RP2040_SIO_BASE + 8, &level);
        if (status != RP2040_OK) {
            return status;
        }
        if (level) {
            result |= 1u << i;
        }
    }
    *value = result;
    return RP2040_OK;
}

static void reset_pads_bank0(rp2040 *chip)
{
    unsigned i;
    chip->peripherals.pads_bank0[0] = 0;
    for (i = 1; i <= 30; ++i) {
        chip->peripherals.pads_bank0[i] = 0x56;
    }
    chip->peripherals.pads_bank0[31] = 0xda;
    chip->peripherals.pads_bank0[32] = 0x5a;
}

static void reset_io_qspi(rp2040 *chip)
{
    unsigned i;
    for (i = 0; i < 6; ++i) {
        chip->peripherals.io_qspi_ctrl[i] = 0x1f;
    }
}

static void reset_pads_qspi(rp2040 *chip)
{
    unsigned i;
    chip->peripherals.pads_qspi[0] = 0;
    chip->peripherals.pads_qspi[1] = 0x56;
    for (i = 2; i <= 5; ++i) {
        chip->peripherals.pads_qspi[i] = 0x52;
    }
    chip->peripherals.pads_qspi[6] = 0x5a;
}

static void reset_timer(rp2040 *chip)
{
    chip->peripherals.timer_time = 0;
    chip->peripherals.timer_latched_high = 0;
    chip->peripherals.timer_write_low = 0;
    chip->peripherals.timer_pause = 0;
    chip->peripherals.timer_interrupt_enable = 0;
    chip->peripherals.timer_interrupt_force = 0;
    chip->peripherals.timer_interrupt_raw = 0;
    memset(chip->peripherals.timer_alarm, 0, sizeof(chip->peripherals.timer_alarm));
    chip->peripherals.timer_armed = 0;
    chip->peripherals.timer_next_alarm = 0;
}

static void reset_rtc(rp2040 *chip)
{
    chip->peripherals.rtc_clkdiv_m1 = 0;
    chip->peripherals.rtc_setup[0] = 0;
    chip->peripherals.rtc_setup[1] = 0;
    chip->peripherals.rtc_ctrl = 0;
    chip->peripherals.rtc_active = false;
    chip->peripherals.rtc_active_configured = false;
    chip->peripherals.rtc_calendar[0] = 0;
    chip->peripherals.rtc_calendar[1] = 0;
    chip->peripherals.rtc_calendar_configured = false;
    chip->peripherals.rtc_source_ticks = 0;
    chip->peripherals.rtc_source_remainder = 0;
}

static void reset_rosc(rp2040 *chip)
{
    chip->peripherals.rosc_random_bit = false;
    chip->peripherals.rosc_random_bit_configured = false;
    chip->peripherals.rosc_random_state = UINT32_C(0xa5a5a5a5);
}

static void reset_usb(rp2040 *chip)
{
    memset(chip->peripherals.usb_addr_endp, 0, sizeof(chip->peripherals.usb_addr_endp));
    chip->peripherals.usb_main_ctrl = 0;
    chip->peripherals.usb_sof_wr = 0;
    chip->peripherals.usb_sie_ctrl = 0;
    chip->peripherals.usb_sie_status = 0;
    chip->peripherals.usb_sie_status_configured = false;
    chip->peripherals.usb_int_ep_ctrl = 0;
    chip->peripherals.usb_ep_abort = 0;
    chip->peripherals.usb_ep_abort_done = 0;
    chip->peripherals.usb_ep_abort_done_configured = false;
    chip->peripherals.usb_ep_stall_arm = 0;
    chip->peripherals.usb_nak_poll = 0x00100010;
    chip->peripherals.usb_muxing = 0;
    chip->peripherals.usb_power = 0;
    chip->peripherals.usb_phy_direct = 0;
    chip->peripherals.usb_phy_override = 0;
    chip->peripherals.usb_phy_trim = 0x1f1f;
    chip->peripherals.usb_phy_inputs = 0;
    chip->peripherals.usb_phy_inputs_configured = false;
    chip->peripherals.usb_interrupt_enable = 0;
    chip->peripherals.usb_interrupt_force = 0;
    memset(chip->peripherals.usb_dpram_valid, 0, sizeof(chip->peripherals.usb_dpram_valid));
}

static void reset_pll(rp2040_pll_state *pll)
{
    pll->cs = 1;
    pll->pwr = 0x2d;
    pll->fbdiv = 0;
    pll->prim = 0x77000;
    pll->locked = false;
    pll->lock_configured = true;
}

static void update_pll_lock(rp2040_pll_state *pll)
{
    bool powered = (pll->pwr & 0x21u) == 0;
    bool valid_feedback = pll->fbdiv >= 16 && pll->fbdiv <= 320;
    pll->locked = powered && valid_feedback;
    pll->lock_configured = true;
}

static uint32_t peripheral_reset_bit(uint32_t address)
{
    switch (address & ~UINT32_C(0x3fff)) {
    case RP2040_DMA_BASE: return RP2040_RESET_DMA;
    case RP2040_IO_BANK0_BASE: return RP2040_RESET_IO_BANK0;
    case RP2040_IO_QSPI_BASE: return RP2040_RESET_IO_QSPI;
    case RP2040_PADS_BANK0_BASE: return RP2040_RESET_PADS_BANK0;
    case RP2040_PADS_QSPI_BASE: return RP2040_RESET_PADS_QSPI;
    case RP2040_PLL_SYS_BASE: return RP2040_RESET_PLL_SYS;
    case RP2040_PLL_USB_BASE: return RP2040_RESET_PLL_USB;
    case RP2040_PWM_BASE: return RP2040_RESET_PWM;
    case RP2040_RTC_BASE: return RP2040_RESET_RTC;
    case RP2040_SPI0_BASE: return RP2040_RESET_SPI0;
    case RP2040_SPI1_BASE: return RP2040_RESET_SPI1;
    case RP2040_TIMER_BASE: return RP2040_RESET_TIMER;
    default: return 0;
    }
}

uint32_t rp2040_atomic_write_value(uint32_t current, uint32_t value, uint32_t address)
{
    switch ((address >> 12) & 3u) {
    case 0: return value;
    case 1: return current ^ value;
    case 2: return current | value;
    default: return current & ~value;
    }
}

static rp2040_status memory_at(rp2040 *chip, uint32_t address, size_t size, const uint8_t **bytes)
{
    if (address < RP2040_BOOTROM_SIZE && size <= RP2040_BOOTROM_SIZE - address) {
        *bytes = &chip->bootrom[address];
        return RP2040_OK;
    }
    if (address >= RP2040_XIP_BASE && address < RP2040_XIP_BASE + UINT32_C(0x01000000)) {
        return rp2040_xip_read(chip, address, size, bytes);
    }
    if (address >= RP2040_USBCTRL_DPRAM_BASE &&
        address - RP2040_USBCTRL_DPRAM_BASE < RP2040_USBCTRL_DPRAM_SIZE) {
        uint32_t offset = address - RP2040_USBCTRL_DPRAM_BASE;
        size_t i;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (size > RP2040_USBCTRL_DPRAM_SIZE - offset) {
            return rp2040_fault(chip, RP2040_UNMAPPED_READ, address);
        }
        for (i = 0; i < size; ++i) {
            if (!chip->peripherals.usb_dpram_valid[offset + i]) {
                return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
            }
        }
        *bytes = &chip->peripherals.usb_dpram[offset];
        return RP2040_OK;
    }
    if (address >= RP2040_SRAM_BASE) {
        uint32_t offset = address - RP2040_SRAM_BASE;
        if (offset < RP2040_SRAM_SIZE && size <= RP2040_SRAM_SIZE - offset) {
            *bytes = &chip->sram[offset];
            return RP2040_OK;
        }
    }
    return rp2040_fault(chip, RP2040_UNMAPPED_READ, address);
}

static rp2040_status usb_dpram_write(rp2040 *chip, uint32_t address, uint32_t value, size_t size)
{
    uint32_t offset = address - RP2040_USBCTRL_DPRAM_BASE;
    size_t i;
    if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (size > RP2040_USBCTRL_DPRAM_SIZE - offset) {
        return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    for (i = 0; i < size; ++i) {
        chip->peripherals.usb_dpram[offset + i] = (uint8_t)(value >> (8u * i));
        chip->peripherals.usb_dpram_valid[offset + i] = true;
    }
    return RP2040_OK;
}

static uint32_t *peripheral_register(rp2040 *chip, uint32_t address, uint32_t *mask)
{
    uint32_t block = address & ~UINT32_C(0x3fff);
    uint32_t offset = address & UINT32_C(0xfff);
    *mask = UINT32_MAX;

    if (block == RP2040_SPI0_BASE || block == RP2040_SPI1_BASE) {
        return rp2040_spi_register(chip, address, mask);
    } else if (block == RP2040_DMA_BASE && (address & UINT32_C(0x3000)) == 0) {
        return rp2040_dma_address_register(chip, address);
    } else if (block == RP2040_XIP_CTRL_BASE && offset == 0) {
        *mask = 0x0bu;
        return &chip->peripherals.xip_ctrl;
    } else if (block == RP2040_CLOCKS_BASE) {
        switch (offset) {
        case 0x30:
            *mask = 0x63;
            return &chip->peripherals.clock_ctrl[RP2040_CLOCK_REF];
        case 0x34:
            *mask = 0x300;
            return &chip->peripherals.clock_div[RP2040_CLOCK_REF];
        case 0x3c:
            *mask = 0xe1;
            return &chip->peripherals.clock_ctrl[RP2040_CLOCK_SYS];
        case 0x40:
            return &chip->peripherals.clock_div[RP2040_CLOCK_SYS];
        case 0x48:
            *mask = 0xce0;
            return &chip->peripherals.peripheral_clock_ctrl[0];
        case 0x54:
        case 0x60:
        case 0x6c:
            *mask = 0x130ce0;
            return &chip->peripherals.peripheral_clock_ctrl[1 + (offset - 0x54) / 0x0c];
        case 0x58:
        case 0x64:
            *mask = 0x300;
            return &chip->peripherals.peripheral_clock_div[(offset - 0x58) / 0x0c];
        case 0x70:
            return &chip->peripherals.peripheral_clock_div[2];
        case 0x78:
            *mask = 0x111ff;
            return &chip->peripherals.clock_sys_resus_ctrl;
        case 0xa0: return &chip->peripherals.wake_enable[0];
        case 0xa4:
            *mask = 0x7fff;
            return &chip->peripherals.wake_enable[1];
        case 0xa8: return &chip->peripherals.sleep_enable[0];
        case 0xac:
            *mask = 0x7fff;
            return &chip->peripherals.sleep_enable[1];
        default: break;
        }
    } else if (block == RP2040_SYSCFG_BASE) {
        switch (offset) {
        case 0x00: return &chip->peripherals.nmi_mask[0];
        case 0x04: return &chip->peripherals.nmi_mask[1];
        default: break;
        }
    } else if (block == RP2040_PADS_BANK0_BASE && offset <= 0x80) {
        *mask = offset == 0 ? 1u : 0xffu;
        return &chip->peripherals.pads_bank0[offset / 4];
    } else if (block == RP2040_IO_BANK0_BASE && offset <= 0xec && (offset & 7u) == 4) {
        *mask = UINT32_C(0x3003331f);
        return &chip->peripherals.gpio_ctrl[offset / 8];
    } else if (block == RP2040_IO_QSPI_BASE && offset <= 0x2c && (offset & 7u) == 4) {
        *mask = UINT32_C(0x3003331f);
        return &chip->peripherals.io_qspi_ctrl[offset / 8];
    } else if (block == RP2040_PADS_QSPI_BASE && offset <= 0x18) {
        *mask = offset == 0 ? 1u : 0xffu;
        return &chip->peripherals.pads_qspi[offset / 4];
    } else if (block == RP2040_XOSC_BASE) {
        if (offset == 0) {
            *mask = 0x00ffffff;
            return &chip->peripherals.xosc_ctrl;
        }
        if (offset == 0x0c) {
            *mask = 0x00103fff;
            return &chip->peripherals.xosc_startup;
        }
    } else if (block == RP2040_PLL_SYS_BASE || block == RP2040_PLL_USB_BASE) {
        rp2040_pll_state *pll = &chip->peripherals.pll[block == RP2040_PLL_SYS_BASE ?
                                                       RP2040_PLL_SYS : RP2040_PLL_USB];
        switch (offset) {
        case 0x00: *mask = 0x13f; return &pll->cs;
        case 0x04: *mask = 0x2d; return &pll->pwr;
        case 0x08: *mask = 0xfff; return &pll->fbdiv;
        case 0x0c: *mask = 0x77000; return &pll->prim;
        default: break;
        }
    } else if (block == RP2040_TIMER_BASE && offset == 0x30) {
        *mask = 1u;
        return &chip->peripherals.timer_pause;
    } else if (block == RP2040_TIMER_BASE && offset == 0x38) {
        *mask = 0xfu;
        return &chip->peripherals.timer_interrupt_enable;
    } else if (block == RP2040_TIMER_BASE && offset == 0x3c) {
        *mask = 0xfu;
        return &chip->peripherals.timer_interrupt_force;
    } else if (block == RP2040_RTC_BASE && offset == 0) {
        *mask = 0xffffu;
        return &chip->peripherals.rtc_clkdiv_m1;
    } else if (block == RP2040_RTC_BASE && (offset == 4 || offset == 8)) {
        *mask = offset == 4 ? UINT32_C(0x00ffff1f) : UINT32_C(0x071f3f3f);
        return &chip->peripherals.rtc_setup[(offset - 4) / 4];
    } else if (block == RP2040_WATCHDOG_BASE) {
        if (offset >= 0x0c && offset <= 0x28) {
            return &chip->peripherals.watchdog_scratch[(offset - 0x0c) / 4];
        }
        if (offset == 0x2c) {
            *mask = 0x3ff;
            return &chip->peripherals.watchdog_tick_control;
        }
    }
    return NULL;
}

rp2040_status rp2040_read32(rp2040 *chip, uint32_t address, uint32_t *value)
{
    if (chip == NULL || value == NULL) return RP2040_INVALID_ARGUMENT;
    return rp2040_load32(chip, address, value);
}

rp2040_status rp2040_read32_mapped(rp2040 *chip, uint32_t address, uint32_t *value)
{
    const uint8_t *bytes;
    uint32_t *reg;
    uint32_t mask;
    rp2040_status status;

    if ((address & ~UINT32_C(0x3fff)) == RP2040_RTC_BASE)
        rp2040_flush_deferred_rtc(chip);
    if ((address & 3u) != 0) {
        return rp2040_fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 0x1000) {
        if (address == RP2040_SIO_BASE) {
            *value = chip->active_core;
            return RP2040_OK;
        }
        if (chip->multicore_enabled && address == RP2040_SIO_BASE + 0x50) {
            rp2040_intercore_fifo *rx = &chip->intercore_fifo[1u - chip->active_core];
            rp2040_intercore_fifo *tx = &chip->intercore_fifo[chip->active_core];
            *value = chip->intercore_errors[chip->active_core] |
                     (rx->count != 0 ? 1u : 0u) | (tx->count < 8 ? 2u : 0u);
            return RP2040_OK;
        }
        if (chip->multicore_enabled && address == RP2040_SIO_BASE + 0x58) {
            rp2040_intercore_fifo *rx = &chip->intercore_fifo[1u - chip->active_core];
            if (rx->count == 0) {
                chip->intercore_errors[chip->active_core] |= 8u;
                *value = 0;
            } else {
                *value = rx->words[rx->head];
                rx->head = (rx->head + 1u) % 8u;
                --rx->count;
            }
            return RP2040_OK;
        }
        if (address == RP2040_SIO_BASE + 4) {
            return rp2040_gpio_sio_read_inputs(chip, value);
        }
        if (address == RP2040_SIO_BASE + 0x10 || address == RP2040_SIO_BASE + 0x20) {
            *value = address == RP2040_SIO_BASE + 0x10 ?
                     chip->peripherals.gpio_sio_out : chip->peripherals.gpio_sio_oe;
            return RP2040_OK;
        }
        if (address == RP2040_SIO_BASE + 8) {
            return read_qspi_inputs(chip, value);
        }
        if (address == RP2040_SIO_BASE + 0x5c) {
            *value = chip->peripherals.spinlocks;
            return RP2040_OK;
        }
        if (address >= RP2040_SIO_BASE + 0x100 && address < RP2040_SIO_BASE + 0x180) {
            uint32_t bit = UINT32_C(1) << ((address - RP2040_SIO_BASE - 0x100) / 4);
            *value = (chip->peripherals.spinlocks & bit) == 0 ? bit : 0;
            chip->peripherals.spinlocks |= bit;
            return RP2040_OK;
        }
        if (address >= RP2040_SIO_BASE + 0x60 && address <= RP2040_SIO_BASE + 0x78) {
            return rp2040_divider_read32(chip, address, value);
        }
    }
    if ((address & ~UINT32_C(0x3fff)) == RP2040_IO_BANK0_BASE &&
        (address & UINT32_C(0xfff)) >= 0xf0 && (address & UINT32_C(0xfff)) <= 0x15c)
        return rp2040_gpio_irq_read(chip, address, value);
    if (address >= RP2040_PWM_BASE &&
        address <= RP2040_PWM_BASE + 0xa0)
        return rp2040_pwm_read(chip, address, value);
    if (address >= RP2040_DMA_BASE && address < RP2040_DMA_BASE + 0x300 &&
        ((address & 0x3fu) == 8 || (address & 0x3fu) == 0x1c ||
         (address & 0x3fu) == 0x24 || (address & 0x3fu) == 0x38))
        return rp2040_dma_count_read(chip, address, value);
    if (address >= RP2040_DMA_BASE + 0x804 && address < RP2040_DMA_BASE + 0xb00 &&
        (address & 0x3fu) == 4)
        return rp2040_dma_count_read(chip, address, value);
    if (address >= RP2040_DMA_BASE && address < RP2040_DMA_BASE + 0x300 &&
        ((address & 0x3fu) == 0x0c || (address & 0x3fu) == 0x10 ||
         (address & 0x3fu) == 0x20 || (address & 0x3fu) == 0x30))
        return rp2040_dma_control_read(chip, address, value);
    if (address == RP2040_DMA_BASE + 0x430)
        return rp2040_dma_trigger_read(chip, address, value);
    if (address == RP2040_DMA_BASE + 0x444)
        return rp2040_dma_trigger_read(chip, address, value);
    if (address >= RP2040_DMA_BASE + 0x400 && address <= RP2040_DMA_BASE + 0x41c &&
        address != RP2040_DMA_BASE + 0x410)
        return rp2040_dma_irq_read(chip, address, value);
    if ((address == RP2040_CLOCKS_BASE + 0x4c || address == RP2040_USBCTRL_REGS_BASE + 0x88) &&
        chip->reserved_read != NULL) {
        if (address == RP2040_USBCTRL_REGS_BASE + 0x88 &&
            (chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0)
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        status = chip->reserved_read(chip->reserved_context, address, value);
        return status == RP2040_OK ? status : rp2040_fault(chip, status, address);
    }
    if (address == RP2040_CLOCKS_BASE + 0x4c && chip->reserved_read == NULL) {
        *value = 0;
        return RP2040_OK;
    }
    if (address == RP2040_SPI0_BASE + 8 || address == RP2040_SPI0_BASE + 0x0c ||
        address == RP2040_SPI1_BASE + 8 || address == RP2040_SPI1_BASE + 0x0c) {
        return rp2040_spi_fifo_read(chip, address, value);
    }
    if (address == RP2040_VTOR) {
        *value = chip->cpu.vector_table_offset;
        return RP2040_OK;
    }
    if (address == UINT32_C(0xe000ed10) && chip->multicore_enabled) {
        *value = chip->cpu.system_control;
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ISER || address == RP2040_NVIC_ICER) {
        *value = chip->cpu.interrupt_enabled;
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ISPR || address == RP2040_NVIC_ICPR) {
        rp2040_timer_update_irq(chip);
        rp2040_dma_update_irq(chip);
        rp2040_intercore_update_irq(chip);
        *value = chip->cpu.interrupt_pending;
        return RP2040_OK;
    }
    if (address == RP2040_RTC_BASE + 0x0c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!chip->peripherals.rtc_active_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.rtc_ctrl | (chip->peripherals.rtc_active ? 2u : 0u);
        return RP2040_OK;
    }
    if (address == RP2040_RTC_BASE + 0x18 || address == RP2040_RTC_BASE + 0x1c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!chip->peripherals.rtc_calendar_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.rtc_calendar[(address - RP2040_RTC_BASE - 0x18) / 4];
        return RP2040_OK;
    }
    if (address >= RP2040_NVIC_IPR_BASE && address < RP2040_NVIC_IPR_BASE + 0x20) {
        *value = chip->cpu.interrupt_priority[(address - RP2040_NVIC_IPR_BASE) / 4];
        return RP2040_OK;
    }
    if (address >= RP2040_XIP_SSI_BASE && address < RP2040_XIP_SSI_BASE + 0x100) {
        return rp2040_ssi_read32(chip, address, value);
    }
    if (address == RP2040_PSM_BASE + 4 && (chip->core1_dormant_enabled || chip->multicore_enabled)) {
        *value = chip->peripherals.psm_force_off;
        return RP2040_OK;
    }
    if (address == RP2040_ROSC_BASE + 0x1c) {
        if (chip->peripherals.rosc_random_bit_configured) {
            *value = chip->peripherals.rosc_random_bit ? 1u : 0u;
        } else {
            uint32_t state = chip->peripherals.rosc_random_state;
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            if (state == 0) state = UINT32_C(0xa5a5a5a5);
            chip->peripherals.rosc_random_state = state;
            chip->peripherals.rosc_random_bit = (state & 1u) != 0;
            *value = chip->peripherals.rosc_random_bit ? 1u : 0u;
        }
        return RP2040_OK;
    }
    if (address == RP2040_XIP_CTRL_BASE + 4) {
        *value = 0;
        return RP2040_OK;
    }
    if (address == RP2040_XIP_CTRL_BASE + 8) {
        *value = 3;
        return RP2040_OK;
    }
    if (address >= RP2040_USBCTRL_REGS_BASE && address < RP2040_USBCTRL_REGS_BASE + 0x40) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_addr_endp[(address - RP2040_USBCTRL_REGS_BASE) / 4];
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x40) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_main_ctrl;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x48) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = 0;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x4c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_sie_ctrl;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x50) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!chip->peripherals.usb_sie_status_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.usb_sie_status;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x54) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_int_ep_ctrl;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x58 || address == RP2040_USBCTRL_REGS_BASE + 0x70) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = 0;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x60) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_ep_abort;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x64) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!chip->peripherals.usb_ep_abort_done_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.usb_ep_abort_done;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x68) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_ep_stall_arm;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x6c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_nak_poll;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x74) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_muxing;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x78) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_power;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x7c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!chip->peripherals.usb_phy_inputs_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.usb_phy_direct | chip->peripherals.usb_phy_inputs;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x80) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_phy_override;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x84) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = chip->peripherals.usb_phy_trim;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x90 || address == RP2040_USBCTRL_REGS_BASE + 0x94) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *value = address == RP2040_USBCTRL_REGS_BASE + 0x90 ? chip->peripherals.usb_interrupt_enable :
                                                            chip->peripherals.usb_interrupt_force;
        return RP2040_OK;
    }
    if (address == RP2040_TBMAN_BASE) {
        *value = 1; /* Physical RP2040 ASIC, not an FPGA. */
        return RP2040_OK;
    }
    if (address == RP2040_VREG_BASE + 8) {
        *value = chip->peripherals.chip_reset_status & UINT32_C(0x01110100);
        return RP2040_OK;
    }
    if (address == RP2040_WATCHDOG_BASE + 0x2c) {
        if (!chip->peripherals.watchdog_tick_status_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.watchdog_tick_control | chip->peripherals.watchdog_tick_status;
        return RP2040_OK;
    }
    if (address == RP2040_CLOCKS_BASE + 0x7c) {
        *value = 0;
        return RP2040_OK;
    }
    if (address == RP2040_CLOCKS_BASE + 0x50 || address == RP2040_CLOCKS_BASE + 0x5c ||
        address == RP2040_CLOCKS_BASE + 0x68 || address == RP2040_CLOCKS_BASE + 0x74) {
        *value = 1;
        return RP2040_OK;
    }
    if (address == RP2040_CLOCKS_BASE + 0x38 || address == RP2040_CLOCKS_BASE + 0x44) {
        rp2040_clock clock = address == RP2040_CLOCKS_BASE + 0x38 ? RP2040_CLOCK_REF : RP2040_CLOCK_SYS;
        if (!chip->peripherals.clock_selected_configured[clock]) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.clock_selected[clock];
        return RP2040_OK;
    }
    if (address == RP2040_XOSC_BASE + 4) {
        if (!chip->peripherals.xosc_status_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = chip->peripherals.xosc_status;
        return RP2040_OK;
    }
    if (address == RP2040_PLL_SYS_BASE || address == RP2040_PLL_USB_BASE) {
        rp2040_pll pll_index = address == RP2040_PLL_SYS_BASE ? RP2040_PLL_SYS : RP2040_PLL_USB;
        rp2040_pll_state *pll = &chip->peripherals.pll[pll_index];
        if ((chip->peripherals.reset_control & peripheral_reset_bit(address)) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (!pll->lock_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        *value = pll->cs | (pll->locked ? UINT32_C(0x80000000) : 0);
        return RP2040_OK;
    }
    if (address == RP2040_RESETS_BASE) {
        *value = chip->peripherals.reset_control;
        return RP2040_OK;
    }
    if (address == RP2040_RESETS_BASE + 8) {
        *value = ~chip->peripherals.reset_control & RP2040_RESET_BITS;
        return RP2040_OK;
    }
    if ((address >= RP2040_TIMER_BASE + 0x10 && address <= RP2040_TIMER_BASE + 0x20) ||
        address == RP2040_TIMER_BASE + 0x34 || address == RP2040_TIMER_BASE + 0x40) {
        return rp2040_timer_read(chip, address, value);
    }
    if (address == RP2040_TIMER_BASE + 0x08 || address == RP2040_TIMER_BASE + 0x0c ||
        address == RP2040_TIMER_BASE + 0x24 || address == RP2040_TIMER_BASE + 0x28) {
        if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (address == RP2040_TIMER_BASE + 0x0c) {
            chip->peripherals.timer_latched_high = (uint32_t)(chip->peripherals.timer_time >> 32);
            *value = (uint32_t)chip->peripherals.timer_time;
        } else if (address == RP2040_TIMER_BASE + 0x08) {
            *value = chip->peripherals.timer_latched_high;
        } else if (address == RP2040_TIMER_BASE + 0x24) {
            *value = (uint32_t)(chip->peripherals.timer_time >> 32);
        } else {
            *value = (uint32_t)chip->peripherals.timer_time;
        }
        return RP2040_OK;
    }
    if ((address & UINT32_C(0x3000)) == 0) {
        reg = peripheral_register(chip, address, &mask);
        if (reg != NULL) {
            if ((chip->peripherals.reset_control & peripheral_reset_bit(address)) != 0) {
                return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
            }
            *value = *reg;
            return RP2040_OK;
        }
    }
    status = memory_at(chip, address, 4, &bytes);
    if (status != RP2040_OK) return status;
    *value = rp2040_read_le32(bytes);
    return RP2040_OK;
}

rp2040_status rp2040_write32(rp2040 *chip, uint32_t address, uint32_t value)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    return rp2040_store32(chip, address, value);
}

rp2040_status rp2040_write32_mapped(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t mask;
    uint32_t *reg;

    if ((address & ~UINT32_C(0x3fff)) == RP2040_RTC_BASE ||
        (address & ~UINT32_C(0x3fff)) == RP2040_RESETS_BASE)
        rp2040_flush_deferred_rtc(chip);
    if ((address & 3u) != 0) {
        return rp2040_fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 0x1000) {
        if (chip->multicore_enabled && address == RP2040_SIO_BASE + 0x50) {
            chip->intercore_errors[chip->active_core] = 0;
            return RP2040_OK;
        }
        if (chip->multicore_enabled && address == RP2040_SIO_BASE + 0x54) {
            rp2040_intercore_fifo *tx = &chip->intercore_fifo[chip->active_core];
            if (tx->count == 8) {
                chip->intercore_errors[chip->active_core] |= 4u;
            } else {
                tx->words[(tx->head + tx->count) % 8u] = value;
                ++tx->count;
            }
            return RP2040_OK;
        }
        if (address >= RP2040_SIO_BASE + 0x60 && address <= RP2040_SIO_BASE + 0x78) {
            return rp2040_divider_write32(chip, address, value);
        }
        if (address >= RP2040_SIO_BASE + 0x10 && address <= RP2040_SIO_BASE + 0x2c) {
            rp2040_gpio_sio_write(chip, address, value);
            return RP2040_OK;
        }
        if (address >= RP2040_SIO_BASE + 0x100 && address < RP2040_SIO_BASE + 0x180) {
            chip->peripherals.spinlocks &= ~(UINT32_C(1) << ((address - RP2040_SIO_BASE - 0x100) / 4));
            return RP2040_OK;
        }
    }
    if ((address & ~UINT32_C(0x3fff)) == RP2040_IO_BANK0_BASE &&
        (address & UINT32_C(0xfff)) >= 0xf0 && (address & UINT32_C(0xfff)) <= 0x15c)
        return rp2040_gpio_irq_write(chip, address, value);
    if ((address & ~UINT32_C(0x3fff)) == RP2040_PWM_BASE &&
        (address & 0xfffu) <= 0xa0)
        return rp2040_pwm_write(chip, address, value);
    if (address >= RP2040_DMA_BASE && address < RP2040_DMA_BASE + 0x300 &&
        ((address & 0x3fu) == 8 || (address & 0x3fu) == 0x1c ||
         (address & 0x3fu) == 0x24 || (address & 0x3fu) == 0x38))
        return rp2040_dma_count_write(chip, address, value);
    if (address >= RP2040_DMA_BASE && address < RP2040_DMA_BASE + 0x300 &&
        ((address & 0x3fu) == 0x2c || (address & 0x3fu) == 0x3c))
        return rp2040_dma_address_trigger_write(chip, address, value);
    if (address >= RP2040_DMA_BASE && address < RP2040_DMA_BASE + 0x300 &&
        ((address & 0x3fu) == 0x0c || (address & 0x3fu) == 0x10 ||
         (address & 0x3fu) == 0x20 || (address & 0x3fu) == 0x30))
        return rp2040_dma_control_write(chip, address, value);
    if (address == RP2040_DMA_BASE + 0x430)
        return rp2040_dma_trigger_write(chip, address, value);
    if (address == RP2040_DMA_BASE + 0x444)
        return rp2040_dma_abort(chip, address, value);
    if (address >= RP2040_DMA_BASE + 0x400 && address <= RP2040_DMA_BASE + 0x41c &&
        address != RP2040_DMA_BASE + 0x410)
        return rp2040_dma_irq_write(chip, address, value);
    if ((chip->core1_dormant_enabled || chip->multicore_enabled) &&
        (address & ~UINT32_C(0x3fff)) == RP2040_PSM_BASE &&
        (address & UINT32_C(0xfff)) == 4) {
        uint32_t previous = chip->peripherals.psm_force_off;
        uint32_t next;
        if ((value & ~UINT32_C(0x10000)) != 0)
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        next = rp2040_atomic_write_value(previous, value, address);
        if (chip->multicore_enabled && chip->active_core == 0 &&
            (previous & 0x10000u) != (next & 0x10000u)) {
            rp2040_status status = reset_core1_cpu(chip, &chip->core1);
            if (status != RP2040_OK) return status;
        }
        chip->peripherals.psm_force_off = next;
        if (chip->multicore_enabled && (previous & 0x10000u) && !(next & 0x10000u))
            rp2040_gpio_irq_update(chip);
        return RP2040_OK;
    }
    if ((address == RP2040_CLOCKS_BASE + 0x4c || address == RP2040_USBCTRL_REGS_BASE + 0x88) &&
        chip->reserved_write != NULL) {
        rp2040_status status;
        if (address == RP2040_USBCTRL_REGS_BASE + 0x88 &&
            (chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0)
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        status = chip->reserved_write(chip->reserved_context, address, value);
        return status == RP2040_OK ? status : rp2040_fault(chip, status, address);
    }
    if (address == RP2040_CLOCKS_BASE + 0x4c && chip->reserved_write == NULL)
        return RP2040_OK;
    if (address == RP2040_USBCTRL_REGS_BASE + 0x88 && value == 0 &&
        (chip->peripherals.reset_control & RP2040_RESET_USBCTRL) == 0 &&
        chip->reserved_write == NULL)
        return RP2040_OK;
    if (address == RP2040_SPI0_BASE + 8 || address == RP2040_SPI1_BASE + 8) {
        return rp2040_spi_fifo_write(chip, address, value);
    }
    if (address == RP2040_SPI0_BASE + 0x20 || address == RP2040_SPI1_BASE + 0x20) {
        return rp2040_spi_clear_interrupt(chip, address, value);
    }
    if (address >= RP2040_USBCTRL_DPRAM_BASE &&
        address - RP2040_USBCTRL_DPRAM_BASE < RP2040_USBCTRL_DPRAM_SIZE) {
        return usb_dpram_write(chip, address, value, 4);
    }
    if ((address >= RP2040_PIO0_BASE + 0x48 && address < RP2040_PIO0_BASE + 0xc8) ||
        (address >= RP2040_PIO1_BASE + 0x48 && address < RP2040_PIO1_BASE + 0xc8)) {
        return rp2040_pio_write_instruction(chip, address, value);
    }
    if (address == RP2040_RTC_BASE + 0x0c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.rtc_ctrl = value & UINT32_C(0x111);
        if ((value & 0x10u) != 0) {
            chip->peripherals.rtc_calendar[0] = chip->peripherals.rtc_setup[0];
            chip->peripherals.rtc_calendar[1] = chip->peripherals.rtc_setup[1];
            chip->peripherals.rtc_calendar_configured = true;
            chip->peripherals.rtc_ctrl &= ~UINT32_C(0x10);
            chip->peripherals.rtc_source_ticks = 0;
            chip->peripherals.rtc_source_remainder = 0;
        }
        chip->peripherals.rtc_active = (value & 1u) != 0;
        chip->peripherals.rtc_active_configured = true;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x104c ||
        address == RP2040_USBCTRL_REGS_BASE + 0x204c ||
        address == RP2040_USBCTRL_REGS_BASE + 0x304c) {
        rp2040_status status = rp2040_write32(
            chip, RP2040_USBCTRL_REGS_BASE + 0x4c,
            rp2040_atomic_write_value(chip->peripherals.usb_sie_ctrl, value, address));
        if (status != RP2040_OK) {
            chip->fault_address = address;
        }
        return status;
    }
    if (address == RP2040_VTOR) {
        chip->cpu.vector_table_offset = value & UINT32_C(0xffffff00);
        return RP2040_OK;
    }
    if (address == UINT32_C(0xe000ed10) && chip->multicore_enabled) {
        if ((value & ~UINT32_C(0x14)) != 0)
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        chip->cpu.system_control = value;
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ISER) {
        chip->cpu.interrupt_enabled |= value;
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ICER) {
        chip->cpu.interrupt_enabled &= ~value;
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ISPR) {
        rp2040_pend_interrupts(&chip->cpu, value);
        return RP2040_OK;
    }
    if (address == RP2040_NVIC_ICPR) {
        chip->cpu.interrupt_pending &= ~value;
        return RP2040_OK;
    }
    if (address >= RP2040_NVIC_IPR_BASE && address < RP2040_NVIC_IPR_BASE + 0x20) {
        chip->cpu.interrupt_priority[(address - RP2040_NVIC_IPR_BASE) / 4] = value & UINT32_C(0xc0c0c0c0);
        return RP2040_OK;
    }
    if (address >= RP2040_XIP_SSI_BASE && address < RP2040_XIP_SSI_BASE + 0x100) {
        return rp2040_ssi_write32(chip, address, value);
    }
    if (address == RP2040_XIP_CTRL_BASE + 4) {
        return RP2040_OK;
    }
    if (address >= RP2040_USBCTRL_REGS_BASE && address < RP2040_USBCTRL_REGS_BASE + 0x40) {
        unsigned index = (address - RP2040_USBCTRL_REGS_BASE) / 4;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.usb_addr_endp[index] = value & (index == 0 ? 0x000f007fu : 0x060f007fu);
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x40) {
        uint32_t next;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (((value & 1u) != 0 && (!chip->usb_disconnected || (value & 2u) != 0)) ||
            ((value & 2u) != 0 && (chip->peripherals.usb_sie_ctrl & UINT32_C(0x10000)) != 0)) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        next = value & UINT32_C(0x80000003);
        if (next != chip->peripherals.usb_main_ctrl) {
            chip->peripherals.usb_sie_status_configured = false;
            chip->peripherals.usb_phy_inputs_configured = false;
        }
        chip->peripherals.usb_main_ctrl = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x44) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.usb_sof_wr = value & 0x7ffu;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x48) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x4c) {
        uint32_t next;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if ((value & UINT32_C(0x0706bf5f)) != 0 ||
            ((value & UINT32_C(0x10000)) != 0 &&
             (!chip->usb_disconnected || (chip->peripherals.usb_main_ctrl & 2u) != 0))) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        next = value & UINT32_C(0xf8010000);
        if (next != chip->peripherals.usb_sie_ctrl) {
            chip->peripherals.usb_sie_status_configured = false;
            chip->peripherals.usb_phy_inputs_configured = false;
        }
        chip->peripherals.usb_sie_ctrl = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x50) {
        uint32_t clear = value & UINT32_C(0xff0f0b10);
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (clear != 0 && !chip->peripherals.usb_sie_status_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        chip->peripherals.usb_sie_status &= ~clear;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x54) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.usb_int_ep_ctrl = value & 0xfffeu;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x58 || address == RP2040_USBCTRL_REGS_BASE + 0x70) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x5c || address == RP2040_USBCTRL_REGS_BASE + 0x8c ||
        address == RP2040_USBCTRL_REGS_BASE + 0x98) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x60) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (chip->peripherals.usb_ep_abort != value) {
            chip->peripherals.usb_ep_abort_done_configured = false;
        }
        chip->peripherals.usb_ep_abort = value;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x64) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (value != 0 && !chip->peripherals.usb_ep_abort_done_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        chip->peripherals.usb_ep_abort_done &= ~value;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x68) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.usb_ep_stall_arm = value & 3u;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x6c) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        chip->peripherals.usb_nak_poll = value & UINT32_C(0x03ff03ff);
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x74) {
        uint32_t next = value & 0x0fu;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (next != chip->peripherals.usb_muxing) {
            chip->peripherals.usb_sie_status_configured = false;
            chip->peripherals.usb_phy_inputs_configured = false;
        }
        chip->peripherals.usb_muxing = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x78) {
        uint32_t next = value & 0x3fu;
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (next != chip->peripherals.usb_power) {
            chip->peripherals.usb_sie_status_configured = false;
            chip->peripherals.usb_phy_inputs_configured = false;
        }
        chip->peripherals.usb_power = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x7c) {
        uint32_t next = value & UINT32_C(0x0000ff77);
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (next != chip->peripherals.usb_phy_direct) {
            chip->peripherals.usb_phy_inputs_configured = false;
            chip->peripherals.usb_sie_status_configured = false;
        }
        chip->peripherals.usb_phy_direct = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x80) {
        uint32_t next = value & UINT32_C(0x00009fff);
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (next != chip->peripherals.usb_phy_override) {
            chip->peripherals.usb_phy_inputs_configured = false;
            chip->peripherals.usb_sie_status_configured = false;
        }
        chip->peripherals.usb_phy_override = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x84) {
        uint32_t next = value & UINT32_C(0x00001f1f);
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (next != chip->peripherals.usb_phy_trim) {
            chip->peripherals.usb_phy_inputs_configured = false;
            chip->peripherals.usb_sie_status_configured = false;
        }
        chip->peripherals.usb_phy_trim = next;
        return RP2040_OK;
    }
    if (address == RP2040_USBCTRL_REGS_BASE + 0x90 || address == RP2040_USBCTRL_REGS_BASE + 0x94) {
        if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (address == RP2040_USBCTRL_REGS_BASE + 0x90) {
            chip->peripherals.usb_interrupt_enable = value & UINT32_C(0x000fffff);
        } else {
            chip->peripherals.usb_interrupt_force = value & UINT32_C(0x000fffff);
        }
        return RP2040_OK;
    }
    if (address == RP2040_VREG_BASE + 8) {
        chip->peripherals.chip_reset_status &= ~(value & UINT32_C(0x01000000));
        return RP2040_OK;
    }
    if ((address & ~UINT32_C(0x3fff)) == RP2040_RESETS_BASE &&
        (address & UINT32_C(0xfff)) == 0) {
        uint32_t current = chip->peripherals.reset_control;
        uint32_t next = rp2040_atomic_write_value(current, value, address) & RP2040_RESET_BITS;
        if ((next & ~current & RP2040_RESET_SYSCFG) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if (chip->peripherals.ssi.tx_active &&
            ((current ^ next) & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if ((next & RP2040_RESET_PADS_BANK0) != 0) {
            reset_pads_bank0(chip);
            chip->peripherals.gpio_inputs_configured = false;
        }
        if ((next & RP2040_RESET_IO_QSPI) != 0) {
            reset_io_qspi(chip);
        }
        if ((next & RP2040_RESET_IO_BANK0) != 0) {
            rp2040_gpio_reset(chip);
        }
        if ((next & RP2040_RESET_PADS_QSPI) != 0) {
            reset_pads_qspi(chip);
        }
        if ((next & RP2040_RESET_PLL_SYS) != 0) {
            reset_pll(&chip->peripherals.pll[RP2040_PLL_SYS]);
        }
        if ((next & RP2040_RESET_PLL_USB) != 0) {
            reset_pll(&chip->peripherals.pll[RP2040_PLL_USB]);
        }
        if (((current ^ next) & (RP2040_RESET_PLL_SYS | RP2040_RESET_PLL_USB)) != 0)
            ++chip->clock_revision;
        if ((next & RP2040_RESET_TIMER) != 0) {
            reset_timer(chip);
        }
        if ((next & RP2040_RESET_USBCTRL) != 0) {
            reset_usb(chip);
        }
        if ((next & RP2040_RESET_RTC) != 0) {
            reset_rtc(chip);
        }
        if ((next & RP2040_RESET_PIO0) != 0) {
            rp2040_pio_reset(chip, 0);
        }
        if ((next & RP2040_RESET_PIO1) != 0) {
            rp2040_pio_reset(chip, 1);
        }
        if ((next & RP2040_RESET_SPI0) != 0) {
            rp2040_spi_reset(chip, 0);
        }
        if ((next & RP2040_RESET_SPI1) != 0) {
            rp2040_spi_reset(chip, 1);
        }
        if ((next & RP2040_RESET_DMA) != 0) {
            rp2040_dma_reset(chip);
        }
        if ((next & RP2040_RESET_PWM) != 0) {
            rp2040_pwm_reset(chip);
        }
        chip->peripherals.reset_control = next;
        if (((current ^ next) & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
            rp2040_flash_qspi_changed(chip);
        }
        return RP2040_OK;
    }
    if ((address >= RP2040_TIMER_BASE + 0x10 && address <= RP2040_TIMER_BASE + 0x20) ||
        address == RP2040_TIMER_BASE + 0x34) {
        return rp2040_timer_write(chip, address, value);
    }
    if (address == RP2040_TIMER_BASE || address == RP2040_TIMER_BASE + 4) {
        if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (address == RP2040_TIMER_BASE + 4) {
            chip->peripherals.timer_write_low = value;
        } else {
            chip->peripherals.timer_time = ((uint64_t)value << 32) | chip->peripherals.timer_write_low;
            rp2040_timer_refresh_deadline(chip);
        }
        return RP2040_OK;
    }
    reg = peripheral_register(chip, address, &mask);
    if (reg != NULL) {
        uint32_t previous = *reg;
        uint32_t next = rp2040_atomic_write_value(previous, value, address) & mask;
        if ((chip->peripherals.reset_control & peripheral_reset_bit(address)) != 0) {
            return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (chip->peripherals.ssi.tx_active &&
            ((address & ~UINT32_C(0x3fff)) == RP2040_IO_QSPI_BASE ||
             (address & ~UINT32_C(0x3fff)) == RP2040_PADS_QSPI_BASE)) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if (reg == &chip->peripherals.clock_sys_resus_ctrl && (next & 0x11100u) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if (reg == &chip->peripherals.xosc_ctrl &&
            next != 0x000aa0u && next != 0xfabaa0u && next != 0xd1eaa0u) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if (reg == &chip->peripherals.spi_ctrl1[0] || reg == &chip->peripherals.spi_ctrl1[1]) {
            unsigned spi = reg == &chip->peripherals.spi_ctrl1[1];
            if ((next & 2u) != 0 && !rp2040_spi_can_enable(chip, spi, next)) {
                return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
            }
        }
        if (reg == &chip->peripherals.spi_ctrl0[0] || reg == &chip->peripherals.spi_ctrl0[1] ||
            reg == &chip->peripherals.spi_prescaler[0] || reg == &chip->peripherals.spi_prescaler[1]) {
            unsigned spi = reg == &chip->peripherals.spi_ctrl0[1] ||
                           reg == &chip->peripherals.spi_prescaler[1];
            bool control = reg == &chip->peripherals.spi_ctrl0[spi];
            if ((chip->peripherals.spi_ctrl1[spi] & 2u) != 0 && next != previous &&
                (chip->peripherals.spi[spi].tx_count != 0 ||
                 (control ? (next & 0x30u) != 0 || (next & 15u) < 3u : next < 2u))) {
                return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
            }
        }
        *reg = next;
        if (reg == &chip->peripherals.clock_ctrl[RP2040_CLOCK_REF] ||
            reg == &chip->peripherals.clock_ctrl[RP2040_CLOCK_SYS] ||
            reg == &chip->peripherals.clock_div[RP2040_CLOCK_REF] ||
            reg == &chip->peripherals.clock_div[RP2040_CLOCK_SYS])
            ++chip->clock_revision;
        if (reg == &chip->peripherals.timer_interrupt_enable ||
            reg == &chip->peripherals.timer_interrupt_force) {
            rp2040_timer_update_irq(chip);
        }
        if (reg == &chip->peripherals.watchdog_tick_control && *reg != previous) {
            chip->peripherals.watchdog_tick_status_configured = false;
        }
        if (reg == &chip->peripherals.rtc_clkdiv_m1 && *reg != previous) {
            chip->peripherals.rtc_source_ticks = 0;
            chip->peripherals.rtc_source_remainder = 0;
        }
        if (reg == &chip->peripherals.xosc_ctrl && next != previous) {
            chip->peripherals.xosc_status_configured = false;
        } else if (reg == &chip->peripherals.xosc_startup && next != previous &&
                   chip->peripherals.xosc_ctrl != UINT32_C(0xfabaa0)) {
            chip->peripherals.xosc_status_configured = false;
        }
        if (reg == &chip->peripherals.xosc_ctrl) {
            if (next == UINT32_C(0xfabaa0)) {
                chip->peripherals.xosc_status = UINT32_C(0x80001000);
                chip->peripherals.xosc_status_configured = true;
            } else if (next == UINT32_C(0x000aa0)) {
                chip->peripherals.xosc_status = 0;
                chip->peripherals.xosc_status_configured = true;
            }
        }
        if (reg == &chip->peripherals.clock_ctrl[RP2040_CLOCK_REF] && next != previous) {
            chip->peripherals.clock_selected_configured[RP2040_CLOCK_REF] = false;
            if ((next & 3u) != 3u) {
                chip->peripherals.clock_selected[RP2040_CLOCK_REF] = UINT32_C(1) << (next & 3u);
                chip->peripherals.clock_selected_configured[RP2040_CLOCK_REF] = true;
            }
        }
        if (reg == &chip->peripherals.clock_ctrl[RP2040_CLOCK_SYS] && next != previous) {
            chip->peripherals.clock_selected_configured[RP2040_CLOCK_SYS] = false;
            chip->peripherals.clock_selected[RP2040_CLOCK_SYS] =
                UINT32_C(1) << (next & 1u);
            chip->peripherals.clock_selected_configured[RP2040_CLOCK_SYS] = true;
        }
        if ((address & ~UINT32_C(0x3fff)) == RP2040_PLL_SYS_BASE ||
            (address & ~UINT32_C(0x3fff)) == RP2040_PLL_USB_BASE) {
            rp2040_pll pll_index = (address & ~UINT32_C(0x3fff)) == RP2040_PLL_SYS_BASE ?
                                    RP2040_PLL_SYS : RP2040_PLL_USB;
            if (next != previous) {
                ++chip->clock_revision;
                chip->peripherals.pll[pll_index].lock_configured = false;
                if (reg == &chip->peripherals.pll[pll_index].pwr)
                    update_pll_lock(&chip->peripherals.pll[pll_index]);
            }
        }
        if (next != previous && ((address & ~UINT32_C(0x3fff)) == RP2040_IO_BANK0_BASE ||
                                 (address & ~UINT32_C(0x3fff)) == RP2040_PADS_BANK0_BASE)) {
            chip->peripherals.gpio_inputs_configured = false;
            if ((address & ~UINT32_C(0x3fff)) == RP2040_IO_BANK0_BASE)
                rp2040_gpio_irq_update(chip);
        }
        if (reg == &chip->peripherals.xip_ctrl && (*reg & 8u) != 0) {
            *reg &= ~UINT32_C(1);
        }
        if (reg == &chip->peripherals.io_qspi_ctrl[1] || reg == &chip->peripherals.pads_qspi[6]) {
            rp2040_flash_qspi_changed(chip);
        }
        return RP2040_OK;
    }
    return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
}

rp2040_status rp2040_read8_mapped(rp2040 *chip, uint32_t address, uint8_t *value)
{
    const uint8_t *bytes;
    rp2040_status status;
    if (address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 4) {
        *value = 0;
        return RP2040_OK;
    }
    if (address < RP2040_BOOTROM_SIZE) {
        *value = chip->bootrom[address];
        return RP2040_OK;
    }
    if (address >= RP2040_XIP_BASE &&
        address - RP2040_XIP_BASE < RP2040_FLASH_SIZE) {
        const uint8_t *bytes;
        status = rp2040_xip_read(chip, address, 1, &bytes);
        if (status != RP2040_OK) return status;
        *value = *bytes;
        return RP2040_OK;
    }
    status = memory_at(chip, address, 1, &bytes);
    if (status != RP2040_OK) return status;
    *value = *bytes;
    return RP2040_OK;
}

rp2040_status rp2040_write8_mapped(rp2040 *chip, uint32_t address, uint8_t value)
{
    if (address >= RP2040_USBCTRL_DPRAM_BASE &&
        address - RP2040_USBCTRL_DPRAM_BASE < RP2040_USBCTRL_DPRAM_SIZE) {
        return usb_dpram_write(chip, address, value, 1);
    }
    return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
}

rp2040_status rp2040_read16_mapped(rp2040 *chip, uint32_t address, uint16_t *value)
{
    const uint8_t *bytes;
    rp2040_status status;

    if ((address & 1u) != 0) {
        return rp2040_fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address >= RP2040_XIP_BASE &&
        address - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2) {
        const uint8_t *bytes;
        status = rp2040_xip_read(chip, address, 2, &bytes);
        if (status != RP2040_OK) return status;
        *value = (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
        return RP2040_OK;
    }
    if (address == RP2040_SIO_BASE || address == RP2040_SIO_BASE + 2) {
        *value = 0;
        return RP2040_OK;
    }
    status = memory_at(chip, address, 2, &bytes);
    if (status != RP2040_OK) return status;
    *value = (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
    return RP2040_OK;
}

rp2040_status rp2040_write16_mapped(rp2040 *chip, uint32_t address, uint16_t value)
{
    if ((address & 1u) != 0) {
        return rp2040_fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address >= RP2040_USBCTRL_DPRAM_BASE &&
        address - RP2040_USBCTRL_DPRAM_BASE < RP2040_USBCTRL_DPRAM_SIZE) {
        return usb_dpram_write(chip, address, value, 2);
    }
    return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
}

rp2040_status rp2040_reset(rp2040 *chip)
{
    uint32_t sp;
    uint32_t vector;
    rp2040_status status;

    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    rp2040_flush_deferred_rtc(chip);
    if (chip->peripherals.ssi.quad_active) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    status = rp2040_read32(chip, 0, &sp);
    if (status != RP2040_OK) {
        return status;
    }
    status = rp2040_read32(chip, 4, &vector);
    if (status != RP2040_OK) {
        return status;
    }
    if ((vector & 1u) == 0) {
        return rp2040_fault(chip, RP2040_INVALID_RESET_VECTOR, 4);
    }
    rp2040_jit_cache_invalidate(chip);
    memset(&chip->cpu, 0, sizeof(chip->cpu));
    memset(&chip->core1, 0, sizeof(chip->core1));
    memset(chip->intercore_fifo, 0, sizeof(chip->intercore_fifo));
    memset(chip->intercore_errors, 0, sizeof(chip->intercore_errors));
    ++chip->clock_revision;
    chip->active_core = 0;
    chip->peripherals.wake_enable[0] = UINT32_MAX;
    chip->peripherals.wake_enable[1] = 0x7fff;
    chip->peripherals.sleep_enable[0] = UINT32_MAX;
    chip->peripherals.sleep_enable[1] = 0x7fff;
    chip->peripherals.clock_ctrl[RP2040_CLOCK_REF] = 0;
    chip->peripherals.clock_ctrl[RP2040_CLOCK_SYS] = 0;
    chip->peripherals.clock_div[RP2040_CLOCK_REF] = 0x100;
    chip->peripherals.clock_div[RP2040_CLOCK_SYS] = 0x100;
    chip->peripherals.clock_selected[RP2040_CLOCK_REF] = 1;
    chip->peripherals.clock_selected[RP2040_CLOCK_SYS] = 1;
    chip->peripherals.clock_selected_configured[RP2040_CLOCK_REF] = true;
    chip->peripherals.clock_selected_configured[RP2040_CLOCK_SYS] = true;
    memset(chip->peripherals.peripheral_clock_ctrl, 0, sizeof(chip->peripherals.peripheral_clock_ctrl));
    chip->peripherals.peripheral_clock_div[0] = 0x100;
    chip->peripherals.peripheral_clock_div[1] = 0x100;
    chip->peripherals.peripheral_clock_div[2] = 0x100;
    chip->peripherals.clock_sys_resus_ctrl = 0xff;
    chip->peripherals.xosc_ctrl = 0;
    chip->peripherals.xosc_startup = 0xc4;
    chip->peripherals.xosc_status = 0;
    chip->peripherals.xosc_status_configured = false;
    chip->peripherals.nmi_mask[0] = 0;
    chip->peripherals.nmi_mask[1] = 0;
    chip->peripherals.chip_reset_status = 0;
    chip->peripherals.xip_ctrl = 3;
    chip->peripherals.reset_control = RP2040_RESET_BITS;
    chip->peripherals.psm_force_off = 0;
    reset_usb(chip);
    chip->peripherals.watchdog_tick_control = 0x200;
    chip->peripherals.watchdog_tick_status = 0;
    chip->peripherals.watchdog_tick_status_configured = false;
    reset_pads_bank0(chip);
    reset_io_qspi(chip);
    rp2040_gpio_reset(chip);
    chip->peripherals.gpio_sio_out = 0;
    chip->peripherals.gpio_sio_oe = 0;
    reset_pads_qspi(chip);
    reset_timer(chip);
    reset_rtc(chip);
    reset_rosc(chip);
    rp2040_pio_reset(chip, 0);
    rp2040_pio_reset(chip, 1);
    rp2040_spi_reset(chip, 0);
    rp2040_spi_reset(chip, 1);
    rp2040_dma_reset(chip);
    rp2040_pwm_reset(chip);
    reset_pll(&chip->peripherals.pll[RP2040_PLL_SYS]);
    reset_pll(&chip->peripherals.pll[RP2040_PLL_USB]);
    rp2040_ssi_reset(chip);
    rp2040_divider_reset(chip);
    chip->core1_divider = chip->peripherals.divider;
    chip->peripherals.spinlocks = 0;
    chip->fault_address = 0;
    chip->fault_instruction = 0;
    chip->flash.address = 0;
    chip->flash.address_bytes = 0;
    chip->flash.phase = 0;
    chip->flash.quad_continuous = false;
    chip->flash.xip_read_ready = false;
    chip->flash.write_enabled = false;
    chip->flash.program_has_data = false;
    memset(chip->flash.program_written, 0, sizeof(chip->flash.program_written));
    memset(chip->flash.program_data, 0, sizeof(chip->flash.program_data));
    rp2040_flash_deselect(chip);
    chip->cpu.registers[REG_SP] = sp & ~UINT32_C(3);
    chip->cpu.registers[REG_PC] = vector & ~UINT32_C(1);
    chip->core1.registers[REG_SP] = sp & ~UINT32_C(3);
    chip->core1.registers[REG_PC] = vector & ~UINT32_C(1);
    return RP2040_OK;
}

static unsigned rtc_days_in_month(unsigned year, unsigned month, bool force_not_leapyear)
{
    switch (month) {
    case 2:
        return (!force_not_leapyear &&
                year % 4u == 0u &&
                (year % 100u != 0u || year % 400u == 0u)) ? 29u : 28u;
    case 4: case 6: case 9: case 11: return 30u;
    default: return 31u;
    }
}

static void rp2040_rtc_advance_one_second(rp2040 *chip)
{
    uint32_t date = chip->peripherals.rtc_calendar[0];
    uint32_t time = chip->peripherals.rtc_calendar[1];
    unsigned year = (date >> 12) & 0xfffu;
    unsigned month = (date >> 8) & 0xfu;
    unsigned day = date & 0x1fu;
    unsigned dotw = (time >> 24) & 7u;
    unsigned hour = (time >> 16) & 0x1fu;
    unsigned minute = (time >> 8) & 0x3fu;
    unsigned second = time & 0x3fu;

    ++second;
    if (second >= 60u) {
        second = 0u;
        ++minute;
        if (minute >= 60u) {
            minute = 0u;
            ++hour;
            if (hour >= 24u) {
                hour = 0u;
                dotw = (dotw + 1u) % 7u;
                ++day;
                if (day > rtc_days_in_month(year, month,
                                             (chip->peripherals.rtc_ctrl & 0x100u) != 0)) {
                    day = 1u;
                    ++month;
                    if (month > 12u) {
                        month = 1u;
                        ++year;
                        if (year > 4095u) year = 0u;
                    }
                }
            }
        }
    }

    chip->peripherals.rtc_calendar[0] =
        ((uint32_t)year << 12) | ((uint32_t)month << 8) | (uint32_t)day;
    chip->peripherals.rtc_calendar[1] =
        ((uint32_t)dotw << 24) | ((uint32_t)hour << 16) |
        ((uint32_t)minute << 8) | (uint32_t)second;
}

static void rp2040_rtc_advance(rp2040 *chip, uint64_t microseconds)
{
    uint64_t whole_seconds;
    uint64_t fractional_microseconds;
    uint64_t divider;
    uint64_t seconds;

    if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0 ||
        !chip->peripherals.rtc_active || !chip->peripherals.rtc_calendar_configured ||
        microseconds == 0) {
        return;
    }

    if (microseconds < UINT64_C(1000000) && chip->peripherals.rtc_source_remainder < 1000000u) {
        uint64_t ticks = microseconds * UINT64_C(46875) + chip->peripherals.rtc_source_remainder;
        chip->peripherals.rtc_source_ticks += ticks / UINT64_C(1000000);
        chip->peripherals.rtc_source_remainder = (uint32_t)(ticks % UINT64_C(1000000));
    } else {
        whole_seconds = microseconds / UINT64_C(1000000);
        fractional_microseconds = microseconds % UINT64_C(1000000);
        chip->peripherals.rtc_source_ticks += whole_seconds * UINT64_C(46875);
        uint64_t fractional_ticks = fractional_microseconds * UINT64_C(46875);
        chip->peripherals.rtc_source_ticks += fractional_ticks / UINT64_C(1000000);
        chip->peripherals.rtc_source_remainder +=
            (uint32_t)(fractional_ticks % UINT64_C(1000000));
        while (chip->peripherals.rtc_source_remainder >= 1000000u) {
            ++chip->peripherals.rtc_source_ticks;
            chip->peripherals.rtc_source_remainder -= 1000000u;
        }
    }

    divider = (uint64_t)chip->peripherals.rtc_clkdiv_m1 + 1u;
    /* Most batches do not accumulate enough source ticks for a second. */
    if (chip->peripherals.rtc_source_ticks < divider) return;
    seconds = chip->peripherals.rtc_source_ticks / divider;
    chip->peripherals.rtc_source_ticks %= divider;
    while (seconds != 0) {
        rp2040_rtc_advance_one_second(chip);
        --seconds;
    }
}

void rp2040_flush_deferred_rtc(rp2040 *chip)
{
    uint64_t microseconds = chip->rtc_deferred_microseconds;
    chip->rtc_deferred_microseconds = 0;
    if (microseconds != 0) rp2040_rtc_advance(chip, microseconds);
}

rp2040_status rp2040_advance_time(rp2040 *chip, uint64_t microseconds)
{
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) == 0 &&
        chip->peripherals.timer_pause == 0) {
        rp2040_timer_advance(chip, microseconds);
    }
    if (chip->rtc_defer && microseconds < UINT64_C(1000000) &&
        chip->rtc_deferred_microseconds < UINT64_C(1000000) - microseconds) {
        chip->rtc_deferred_microseconds += microseconds;
    } else {
        rp2040_flush_deferred_rtc(chip);
        rp2040_rtc_advance(chip, microseconds);
    }
    return RP2040_OK;
}

rp2040_status rp2040_set_watchdog_tick_status(rp2040 *chip, bool running, unsigned count)
{
    if (chip == NULL || count > 0x1ffu) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->peripherals.watchdog_tick_status = (count << 11) | (running ? 0x400u : 0);
    chip->peripherals.watchdog_tick_status_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_rtc_active(rp2040 *chip, bool active)
{
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    rp2040_flush_deferred_rtc(chip);
    if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_RTC_BASE + 0x0c);
    }
    chip->peripherals.rtc_active = active;
    chip->peripherals.rtc_active_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_rtc_calendar(rp2040 *chip, uint32_t date, uint32_t time)
{
    if (chip == NULL || (date & ~UINT32_C(0x00ffff1f)) != 0 ||
        (time & ~UINT32_C(0x071f3f3f)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    rp2040_flush_deferred_rtc(chip);
    if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_RTC_BASE + 0x1c);
    }
    chip->peripherals.rtc_calendar[0] = date;
    chip->peripherals.rtc_calendar[1] = time;
    chip->peripherals.rtc_calendar_configured = true;
    chip->peripherals.rtc_source_ticks = 0;
    chip->peripherals.rtc_source_remainder = 0;
    return RP2040_OK;
}

rp2040_status rp2040_complete_rtc_load(rp2040 *chip, uint32_t date, uint32_t time)
{
    rp2040_status status;
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    rp2040_flush_deferred_rtc(chip);
    if ((chip->peripherals.reset_control & RP2040_RESET_RTC) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_RTC_BASE + 0x0c);
    if ((chip->peripherals.rtc_ctrl & 0x10u) == 0) return RP2040_INVALID_ARGUMENT;
    status = rp2040_set_rtc_calendar(chip, date, time);
    if (status != RP2040_OK) return status;
    chip->peripherals.rtc_ctrl &= ~UINT32_C(0x10);
    return RP2040_OK;
}

rp2040_status rp2040_send_event(rp2040 *chip)
{
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->cpu.event_pending = true;
    chip->cpu.event_state_known = true;
    if (chip->multicore_enabled &&
        (chip->peripherals.psm_force_off & 0x10000u) == 0) {
        chip->core1.event_pending = true;
        chip->core1.event_state_known = true;
    }
    return RP2040_OK;
}

rp2040_status rp2040_set_clock_selected(rp2040 *chip, rp2040_clock clock, uint32_t selected)
{
    if (chip == NULL || (clock != RP2040_CLOCK_REF && clock != RP2040_CLOCK_SYS) ||
        (selected != 0 && selected != 1 && selected != 2 &&
         !(clock == RP2040_CLOCK_REF && selected == 4))) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->peripherals.clock_selected[clock] = selected;
    chip->peripherals.clock_selected_configured[clock] = true;
    ++chip->clock_revision;
    return RP2040_OK;
}

/* The RP2040 PLL reference is the board's 12 MHz crystal. Return zero for
 * disabled, invalid, or bypassed configurations that are not modeled. */
static uint64_t pll_frequency_hz(const rp2040 *chip, rp2040_pll index)
{
    const rp2040_pll_state *pll = &chip->peripherals.pll[index];
    uint32_t reset = index == RP2040_PLL_SYS ? RP2040_RESET_PLL_SYS : RP2040_RESET_PLL_USB;
    uint32_t refdiv = pll->cs & 0x3fu;
    uint32_t postdiv1 = (pll->prim >> 16) & 7u;
    uint32_t postdiv2 = (pll->prim >> 12) & 7u;
    if ((chip->peripherals.reset_control & reset) != 0 || (pll->pwr & 0x29u) != 0 ||
        (pll->cs & 0x100u) != 0 || refdiv == 0 || postdiv1 == 0 || postdiv2 == 0 ||
        pll->fbdiv < 16 || pll->fbdiv > 320)
        return 0;
    return UINT64_C(12000000) * pll->fbdiv / ((uint64_t)refdiv * postdiv1 * postdiv2);
}

uint64_t rp2040_clock_frequency_hz(const rp2040 *chip, rp2040_clock clock)
{
    uint32_t div, source;
    uint64_t frequency;
    if (chip == NULL || (clock != RP2040_CLOCK_REF && clock != RP2040_CLOCK_SYS))
        return 0;
    if (!chip->peripherals.clock_selected_configured[clock])
        return 0;
    div = chip->peripherals.clock_div[clock];
    if (div == 0) return 0;
    if (clock == RP2040_CLOCK_REF) {
        source = chip->peripherals.clock_selected[clock];
        if (source == 1) frequency = UINT64_C(6500000);
        else if (source == 2) frequency = pll_frequency_hz(chip, RP2040_PLL_USB);
        else if (source == 4) frequency = UINT64_C(12000000);
        else return 0;
    } else {
        source = chip->peripherals.clock_selected[clock];
        if (source == 1) {
            frequency = rp2040_clock_frequency_hz(chip, RP2040_CLOCK_REF);
        } else if (source == 2) {
            uint32_t aux = (chip->peripherals.clock_ctrl[clock] >> 5) & 7u;
            if (aux == 0) frequency = pll_frequency_hz(chip, RP2040_PLL_SYS);
            else if (aux == 1) frequency = pll_frequency_hz(chip, RP2040_PLL_USB);
            else if (aux == 2) frequency = UINT64_C(48000000);
            else if (aux == 3) frequency = UINT64_C(6500000);
            else if (aux == 4) frequency = UINT64_C(12000000);
            else return 0;
        } else {
            return 0;
        }
    }
    return frequency * UINT64_C(256) / div;
}

uint64_t rp2040_clock_cycles_per_step(const rp2040 *chip, rp2040_clock clock)
{
    uint64_t frequency;
    if (chip == NULL) return 0;
    frequency = rp2040_clock_frequency_hz(chip, clock);
    if (frequency == 0) return 0;
    return frequency / UINT64_C(125000000);
}

rp2040_status rp2040_set_xosc_status(rp2040 *chip, uint32_t status)
{
    if (chip == NULL || (status & ~UINT32_C(0x81001000)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->peripherals.xosc_status = status;
    chip->peripherals.xosc_status_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_rosc_random_bit(rp2040 *chip, bool bit)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    chip->peripherals.rosc_random_bit = bit;
    chip->peripherals.rosc_random_bit_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_usb_sie_status(rp2040 *chip, uint32_t status)
{
    if (chip == NULL || (status & ~UINT32_C(0xff0f0f1d)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_USBCTRL_REGS_BASE + 0x50);
    }
    chip->peripherals.usb_sie_status = status;
    chip->peripherals.usb_sie_status_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_usb_abort_done(rp2040 *chip, uint32_t done)
{
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_USBCTRL_REGS_BASE + 0x64);
    }
    chip->peripherals.usb_ep_abort_done = done;
    chip->peripherals.usb_ep_abort_done_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_usb_phy_inputs(rp2040 *chip, uint32_t inputs)
{
    if (chip == NULL || (inputs & ~UINT32_C(0x007f0000)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((chip->peripherals.reset_control & RP2040_RESET_USBCTRL) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_USBCTRL_REGS_BASE + 0x7c);
    }
    chip->peripherals.usb_phy_inputs = inputs;
    chip->peripherals.usb_phy_inputs_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_usb_disconnected(rp2040 *chip, bool disconnected)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if (!disconnected && ((chip->peripherals.usb_main_ctrl & 1u) != 0 ||
                          (chip->peripherals.usb_sie_ctrl & UINT32_C(0x10000)) != 0))
        return RP2040_UNSUPPORTED_PERIPHERAL;
    chip->usb_disconnected = disconnected;
    return RP2040_OK;
}

rp2040_status rp2040_set_pll_locked(rp2040 *chip, rp2040_pll pll, bool locked)
{
    uint32_t base;
    if (chip == NULL || (pll != RP2040_PLL_SYS && pll != RP2040_PLL_USB)) {
        return RP2040_INVALID_ARGUMENT;
    }
    base = pll == RP2040_PLL_SYS ? RP2040_PLL_SYS_BASE : RP2040_PLL_USB_BASE;
    if ((chip->peripherals.reset_control & peripheral_reset_bit(base)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, base);
    }
    chip->peripherals.pll[pll].locked = locked;
    chip->peripherals.pll[pll].lock_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_qspi_inputs(rp2040 *chip, uint32_t levels)
{
    if (chip == NULL || (levels & ~UINT32_C(0x3f)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->peripherals.ssi.tx_active &&
        (!chip->qspi_inputs_configured || chip->qspi_input_levels != levels)) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    chip->qspi_input_levels = levels;
    chip->qspi_inputs_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_init(rp2040 *chip, const uint8_t *bootrom, size_t size)
{
    if (chip == NULL || bootrom == NULL || size != RP2040_BOOTROM_SIZE) {
        return RP2040_INVALID_ARGUMENT;
    }
    memmove(chip->bootrom, bootrom, RP2040_BOOTROM_SIZE);
    chip->jit_enabled = false;
    chip->jit_cache = NULL;
    chip->rtc_defer = false;
    chip->rtc_deferred_microseconds = 0;
    memset(&chip->cpu, 0, sizeof(chip->cpu));
    memset(chip->sram, 0, sizeof(chip->sram));
    memset(chip->peripherals.watchdog_scratch, 0, sizeof(chip->peripherals.watchdog_scratch));
    chip->qspi_input_levels = 0;
    chip->qspi_inputs_configured = false;
    chip->usb_disconnected = true;
    chip->core1_dormant_enabled = false;
    chip->multicore_enabled = false;
    chip->reserved_read = NULL;
    chip->reserved_write = NULL;
    chip->reserved_context = NULL;
    chip->flash.image = NULL;
    chip->flash.writable_image = NULL;
    chip->flash.editor_program_image = NULL;
    chip->flash.status1_configured = false;
    chip->flash.status2_configured = false;
    chip->flash.unique_id_configured = false;
    chip->flash.quad_continuous = false;
    chip->flash.xip_read_ready = false;
    chip->flash.write_enabled = false;
    chip->flash.phase = 0;
    chip->fault_address = 0;
    chip->fault_instruction = 0;
    rp2040_ssi_reset(chip);
    return rp2040_reset(chip);
}

rp2040_status rp2040_set_reserved_handlers(rp2040 *chip, rp2040_reserved_read_fn read_handler,
                                          rp2040_reserved_write_fn write_handler, void *context)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    chip->reserved_read = read_handler;
    chip->reserved_write = write_handler;
    chip->reserved_context = context;
    return RP2040_OK;
}

rp2040_status rp2040_set_core1_dormant(rp2040 *chip, bool enabled)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    chip->core1_dormant_enabled = enabled;
    return RP2040_OK;
}

rp2040_status rp2040_set_multicore_enabled(rp2040 *chip, bool enabled)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if (chip->multicore_enabled == enabled) return RP2040_OK;
    chip->multicore_enabled = enabled;
    if (rp2040_core1_running(chip)) rp2040_gpio_irq_update(chip);
    return RP2040_OK;
}

void rp2040_intercore_update_irq(rp2040 *chip)
{
    unsigned core = chip->active_core;
    unsigned irq = 15u + core;
    if (chip->multicore_enabled &&
        (chip->intercore_errors[core] != 0 || chip->intercore_fifo[1u - core].count != 0) &&
        chip->cpu.active_exception != irq + 16u)
        rp2040_pend_interrupts(&chip->cpu, UINT32_C(1) << irq);
}

rp2040_status rp2040_step_core1(rp2040 *chip)
{
    rp2040_cpu saved_cpu;
    rp2040_divider_state saved_divider;
    rp2040_status status;
    if (chip == NULL || !chip->multicore_enabled || chip->active_core != 0)
        return RP2040_INVALID_ARGUMENT;
    if ((chip->peripherals.psm_force_off & 0x10000u) != 0) return RP2040_WAITING_EVENT;
    saved_cpu = chip->cpu;
    saved_divider = chip->peripherals.divider;
    chip->cpu = chip->core1;
    chip->peripherals.divider = chip->core1_divider;
    chip->core1 = saved_cpu;
    chip->active_core = 1;
    status = rp2040_step(chip);
    if (status == RP2040_OK && (chip->peripherals.psm_force_off & 0x10000u) != 0)
        status = reset_core1_cpu(chip, &chip->cpu);
    chip->active_core = 0;
    saved_cpu = chip->cpu;
    chip->cpu = chip->core1;
    chip->core1 = saved_cpu;
    chip->core1_divider = chip->peripherals.divider;
    chip->peripherals.divider = saved_divider;
    return status;
}
