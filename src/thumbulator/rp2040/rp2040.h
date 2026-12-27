// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_H
#define THUMBULATOR_RP2040_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RP2040_BOOTROM_SIZE (16u * 1024u)
#define RP2040_FLASH_SIZE (2u * 1024u * 1024u)
#define RP2040_XIP_BASE UINT32_C(0x10000000)
#define RP2040_XIP_CTRL_BASE UINT32_C(0x14000000)
#define RP2040_XIP_SSI_BASE UINT32_C(0x18000000)
#define RP2040_VTOR UINT32_C(0xe000ed08)
#define RP2040_NVIC_IPR_BASE UINT32_C(0xe000e400)
#define RP2040_NVIC_ISER UINT32_C(0xe000e100)
#define RP2040_NVIC_ICER UINT32_C(0xe000e180)
#define RP2040_NVIC_ISPR UINT32_C(0xe000e200)
#define RP2040_NVIC_ICPR UINT32_C(0xe000e280)
#define RP2040_SRAM_SIZE (264u * 1024u)
#define RP2040_SRAM_BASE UINT32_C(0x20000000)
#define RP2040_SYSCFG_BASE UINT32_C(0x40004000)
#define RP2040_CLOCKS_BASE UINT32_C(0x40008000)
#define RP2040_RESETS_BASE UINT32_C(0x4000c000)
#define RP2040_IO_BANK0_BASE UINT32_C(0x40014000)
#define RP2040_IO_QSPI_BASE UINT32_C(0x40018000)
#define RP2040_PADS_BANK0_BASE UINT32_C(0x4001c000)
#define RP2040_PADS_QSPI_BASE UINT32_C(0x40020000)
#define RP2040_XOSC_BASE UINT32_C(0x40024000)
#define RP2040_PLL_SYS_BASE UINT32_C(0x40028000)
#define RP2040_PLL_USB_BASE UINT32_C(0x4002c000)
#define RP2040_SPI0_BASE UINT32_C(0x4003c000)
#define RP2040_SPI1_BASE UINT32_C(0x40040000)
#define RP2040_PWM_BASE UINT32_C(0x40050000)
#define RP2040_TIMER_BASE UINT32_C(0x40054000)
#define RP2040_WATCHDOG_BASE UINT32_C(0x40058000)
#define RP2040_RTC_BASE UINT32_C(0x4005c000)
#define RP2040_ROSC_BASE UINT32_C(0x40060000)
#define RP2040_VREG_BASE UINT32_C(0x40064000)
#define RP2040_TBMAN_BASE UINT32_C(0x4006c000)
#define RP2040_DMA_BASE UINT32_C(0x50000000)
#define RP2040_USBCTRL_DPRAM_BASE UINT32_C(0x50100000)
#define RP2040_USBCTRL_DPRAM_SIZE 4096u
#define RP2040_USBCTRL_REGS_BASE UINT32_C(0x50110000)
#define RP2040_PIO0_BASE UINT32_C(0x50200000)
#define RP2040_PIO1_BASE UINT32_C(0x50300000)
#define RP2040_SIO_BASE UINT32_C(0xd0000000)
#define RP2040_RESET_DMA UINT32_C(0x00000004)
#define RP2040_RESET_IO_BANK0 UINT32_C(0x00000020)
#define RP2040_RESET_IO_QSPI UINT32_C(0x00000040)
#define RP2040_RESET_PADS_BANK0 UINT32_C(0x00000100)
#define RP2040_RESET_PADS_QSPI UINT32_C(0x00000200)
#define RP2040_RESET_PIO0 UINT32_C(0x00000400)
#define RP2040_RESET_PIO1 UINT32_C(0x00000800)
#define RP2040_RESET_PLL_SYS UINT32_C(0x00001000)
#define RP2040_RESET_PLL_USB UINT32_C(0x00002000)
#define RP2040_RESET_PWM UINT32_C(0x00004000)
#define RP2040_RESET_RTC UINT32_C(0x00008000)
#define RP2040_RESET_SPI0 UINT32_C(0x00010000)
#define RP2040_RESET_SPI1 UINT32_C(0x00020000)
#define RP2040_RESET_SYSCFG UINT32_C(0x00040000)
#define RP2040_RESET_TIMER UINT32_C(0x00200000)
#define RP2040_RESET_USBCTRL UINT32_C(0x01000000)
#define RP2040_RESET_BITS UINT32_C(0x01ffffff)
#define RP2040_PSM_BASE UINT32_C(0x40010000)

typedef enum {
    RP2040_OK,
    RP2040_INVALID_ARGUMENT,
    RP2040_INVALID_RESET_VECTOR,
    RP2040_INVALID_BRANCH_TARGET,
    RP2040_UNALIGNED_ACCESS,
    RP2040_UNMAPPED_READ,
    RP2040_UNMAPPED_WRITE,
    RP2040_UNSUPPORTED_INSTRUCTION,
    RP2040_UNSUPPORTED_PERIPHERAL,
    RP2040_PERIPHERAL_IN_RESET,
    RP2040_INPUT_UNAVAILABLE,
    RP2040_UNSUPPORTED_EXCEPTION,
    RP2040_WAITING_EVENT,
    RP2040_UNSUPPORTED_BACKEND
} rp2040_status;

typedef rp2040_status (*rp2040_reserved_read_fn)(void *context, uint32_t address, uint32_t *value);
typedef rp2040_status (*rp2040_reserved_write_fn)(void *context, uint32_t address, uint32_t value);

typedef enum {
    RP2040_CLOCK_REF,
    RP2040_CLOCK_SYS
} rp2040_clock;

typedef enum {
    RP2040_PLL_SYS,
    RP2040_PLL_USB
} rp2040_pll;

typedef struct {
    uint32_t registers[16];
    uint32_t vector_table_offset;
    uint32_t system_control;
    uint32_t interrupt_priority[8];
    uint32_t interrupt_pending;
    uint32_t interrupt_enabled;
    unsigned active_exception;
    bool primask;
    bool negative;
    bool zero;
    bool carry;
    bool overflow;
    bool event_pending;
    bool event_state_known;
    bool waiting_for_event;
    bool waiting_for_interrupt;
} rp2040_cpu;

typedef struct {
    uint32_t ctrlr0;
    uint32_t ctrlr1;
    uint32_t enabled;
    uint32_t slave_enable;
    uint32_t baud_rate;
    uint32_t rx_sample_delay;
    uint32_t spi_ctrlr0;
    uint32_t tx_fifo[16];
    unsigned tx_head;
    unsigned tx_count;
    uint32_t tx_shift;
    uint32_t tx_clocks_remaining;
    bool tx_active;
    bool quad_active;
    uint32_t rx_fifo[16];
    unsigned rx_head;
    unsigned rx_count;
} rp2040_ssi_state;

typedef struct {
    const uint8_t *image;
    uint8_t *writable_image;
    uint8_t *editor_program_image;
    uint32_t address;
    unsigned phase;
    unsigned address_bytes;
    uint8_t status1;
    uint8_t status2;
    uint8_t unique_id[8];
    uint8_t program_data[256];
    bool program_written[256];
    bool program_has_data;
    bool status2_configured;
    bool status1_configured;
    bool unique_id_configured;
    bool quad_continuous;
    bool xip_read_ready;
    bool write_enabled;
} rp2040_flash_state;

typedef struct {
    uint32_t dividend;
    uint32_t divisor;
    uint32_t quotient;
    uint32_t remainder;
    unsigned cycles_remaining;
    bool signed_mode;
    bool dirty;
    bool quotient_valid;
    bool remainder_valid;
} rp2040_divider_state;

typedef struct {
    uint32_t cs;
    uint32_t pwr;
    uint32_t fbdiv;
    uint32_t prim;
    bool locked;
    bool lock_configured;
} rp2040_pll_state;

typedef struct {
    uint16_t tx_fifo[8];
    uint16_t rx_fifo[8];
    unsigned tx_head;
    unsigned tx_count;
    unsigned rx_head;
    unsigned rx_count;
    uint32_t dma_control;
    bool rx_overrun;
} rp2040_spi_state;

typedef struct {
    uint32_t read_addr;
    uint32_t write_addr;
    uint32_t transfer_count;
    uint32_t reload_count;
    uint32_t control;
} rp2040_dma_channel;

typedef struct {
    uint32_t control;
    uint32_t divider;
    uint32_t counter;
    uint32_t compare;
    uint32_t top;
    uint32_t active_top;
    uint32_t active_compare;
    uint32_t clock_remainder;
    bool counter_known;
    bool counting_down;
    bool input_high;
    bool input_known;
} rp2040_pwm_slice;

typedef struct {
    uint32_t wake_enable[2];
    uint32_t sleep_enable[2];
    uint32_t clock_ctrl[2];
    uint32_t clock_div[2];
    uint32_t clock_selected[2];
    bool clock_selected_configured[2];
    uint32_t peripheral_clock_ctrl[4];
    uint32_t peripheral_clock_div[3];
    uint32_t clock_sys_resus_ctrl;
    uint32_t xosc_ctrl;
    uint32_t xosc_startup;
    uint32_t xosc_status;
    bool xosc_status_configured;
    bool rosc_random_bit;
    bool rosc_random_bit_configured;
    uint32_t rosc_random_state;
    rp2040_pll_state pll[2];
    uint32_t nmi_mask[2];
    uint32_t chip_reset_status;
    uint32_t xip_ctrl;
    uint32_t reset_control;
    uint32_t psm_force_off;
    uint32_t pads_bank0[33];
    uint32_t gpio_ctrl[30];
    uint32_t gpio_sio_out;
    uint32_t gpio_sio_oe;
    uint32_t gpio_input_levels;
    uint32_t gpio_irq_edges[4];
    uint32_t gpio_irq_enable[2][4];
    uint32_t gpio_irq_force[2][4];
    bool gpio_irq_active[2];
    bool gpio_inputs_configured;
    uint32_t io_qspi_ctrl[6];
    uint32_t pads_qspi[7];
    uint64_t timer_time;
    uint32_t timer_latched_high;
    uint32_t timer_write_low;
    uint32_t timer_pause;
    uint32_t timer_interrupt_enable;
    uint32_t timer_interrupt_force;
    uint32_t timer_interrupt_raw;
    uint32_t timer_alarm[4];
    uint32_t timer_armed;
    uint32_t timer_next_alarm; /* Derived from the armed alarms and timer time. */
    uint32_t watchdog_scratch[8];
    uint32_t watchdog_tick_control;
    uint32_t watchdog_tick_status;
    bool watchdog_tick_status_configured;
    uint32_t rtc_clkdiv_m1;
    uint32_t rtc_setup[2];
    uint32_t rtc_ctrl;
    bool rtc_active;
    bool rtc_active_configured;
    uint32_t rtc_calendar[2];
    bool rtc_calendar_configured;
    uint64_t rtc_source_ticks;
    uint32_t rtc_source_remainder;
    uint32_t spi_prescaler[2];
    uint32_t spi_ctrl0[2];
    uint32_t spi_ctrl1[2];
    rp2040_spi_state spi[2];
    rp2040_dma_channel dma[12];
    uint32_t dma_active;
    rp2040_pwm_slice pwm[8];
    uint32_t pwm_enabled;
    uint32_t dma_interrupt_raw;
    uint32_t dma_interrupt_enable[2];
    uint32_t dma_interrupt_force[2];
    uint32_t usb_addr_endp[16];
    uint32_t usb_main_ctrl;
    uint32_t usb_sof_wr;
    uint32_t usb_sie_ctrl;
    uint32_t usb_sie_status;
    bool usb_sie_status_configured;
    uint32_t usb_int_ep_ctrl;
    uint32_t usb_ep_abort;
    uint32_t usb_ep_abort_done;
    bool usb_ep_abort_done_configured;
    uint32_t usb_ep_stall_arm;
    uint32_t usb_nak_poll;
    uint32_t usb_muxing;
    uint32_t usb_power;
    uint32_t usb_phy_direct;
    uint32_t usb_phy_override;
    uint32_t usb_phy_trim;
    uint32_t usb_phy_inputs;
    bool usb_phy_inputs_configured;
    uint32_t usb_interrupt_enable;
    uint32_t usb_interrupt_force;
    uint8_t usb_dpram[RP2040_USBCTRL_DPRAM_SIZE];
    bool usb_dpram_valid[RP2040_USBCTRL_DPRAM_SIZE];
    uint16_t pio_instruction[2][32];
    bool pio_instruction_valid[2][32];
    rp2040_ssi_state ssi;
    rp2040_divider_state divider;
    uint32_t spinlocks;
} rp2040_peripherals;

typedef struct {
    uint32_t words[8];
    unsigned head;
    unsigned count;
} rp2040_intercore_fifo;

struct rp2040_jit_cache;

typedef struct {
    rp2040_cpu cpu;
    rp2040_cpu core1;
    rp2040_peripherals peripherals;
    rp2040_divider_state core1_divider;
    rp2040_intercore_fifo intercore_fifo[2];
    uint32_t intercore_errors[2];
    unsigned active_core;
    bool experimental_multicore;
    uint64_t clock_revision;
    /* Transient board-run batching state, never part of a save state. */
    uint64_t rtc_deferred_microseconds;
    bool rtc_defer;
    uint8_t bootrom[RP2040_BOOTROM_SIZE];
    uint8_t sram[RP2040_SRAM_SIZE];
    rp2040_flash_state flash;
    uint32_t qspi_input_levels;
    bool qspi_inputs_configured;
    bool usb_disconnected;
    bool experimental_core1_dormant;
    bool jit_enabled;
    struct rp2040_jit_cache *jit_cache;
    rp2040_reserved_read_fn reserved_read;
    rp2040_reserved_write_fn reserved_write;
    void *reserved_context;
    /* Most recent fault address and most recently fetched instruction. */
    uint32_t fault_address;
    uint16_t fault_instruction;
} rp2040;

/* PC is the next instruction address, not the pipelined PC value.
 * A failed step leaves PC at the instruction that could not execute. */
/* Before reinitializing a chip that used JIT, call rp2040_jit_destroy first. */
rp2040_status rp2040_init(rp2040 *chip, const uint8_t *bootrom, size_t size);
/* Select the experimental native backend. Unsupported instructions continue
 * through the interpreter; the option is off by default. */
rp2040_status rp2040_set_jit_enabled(rp2040 *chip, bool enabled);
/* Release native translation mappings before discarding or reinitializing a chip. */
void rp2040_jit_destroy(rp2040 *chip);
/* Optional experimental handlers for the undocumented clock +0x4c and USB
 * +0x88 slots only. NULL handlers leave accesses unmapped. Context must remain
 * valid until handlers are replaced or the chip is reinitialized. */
rp2040_status rp2040_set_reserved_handlers(rp2040 *chip, rp2040_reserved_read_fn read_handler,
                                          rp2040_reserved_write_fn write_handler, void *context);
/* Attach a caller-owned 2 MiB read-only image, which must remain valid while attached. */
rp2040_status rp2040_attach_flash(rp2040 *chip, const uint8_t *image, size_t size);
/* Permit writes to the attached caller-owned image, which must be writable and remain valid. */
rp2040_status rp2040_set_flash_writable(rp2040 *chip, uint8_t *image, size_t size);
/* Supply status register 1's nonvolatile bits; BUSY and WEL are modeled separately. */
rp2040_status rp2040_set_flash_status1(rp2040 *chip, uint8_t value);
/* Supply the attached flash's status register 2, which is not stored in the image. */
rp2040_status rp2040_set_flash_status2(rp2040 *chip, uint8_t value);
/* Supply the attached flash's eight-byte factory unique ID, in wire order. */
rp2040_status rp2040_set_flash_unique_id(rp2040 *chip, const uint8_t id[8]);
/* Enable the pinned Code Editor ROM's BKPT 27 flash-copy hook on the attached
 * writable image; pass NULL and size zero to disable. Not hardware emulation. */
rp2040_status rp2040_set_experimental_editor_flash_program(rp2040 *chip, uint8_t *image, size_t size);
/* Supply USB SIE status; USB reset invalidates it. */
rp2040_status rp2040_set_usb_sie_status(rp2040 *chip, uint32_t status);
/* Supply USB endpoint abort-completion bits; reset or abort changes invalidate them. */
rp2040_status rp2040_set_usb_abort_done(rp2040 *chip, uint32_t done);
/* Supply USB PHY direct input bits; relevant configuration changes invalidate them. */
rp2040_status rp2040_set_usb_phy_inputs(rp2040 *chip, uint32_t inputs);
/* Opt in to the limited, disconnected device-mode USB register model.
 * Host mode, USB traffic and interrupts are not modeled. */
rp2040_status rp2040_set_usb_disconnected(rp2040 *chip, bool disconnected);
/* Reset CPU and peripherals; SRAM, watchdog scratch, flash and external inputs are preserved.
 * Reset during an active quad transfer is unsupported. */
rp2040_status rp2040_reset(rp2040 *chip);
rp2040_status rp2040_step(rp2040 *chip);
/* Enable the experimental second processor before executing either core. */
rp2040_status rp2040_set_experimental_multicore(rp2040 *chip, bool enabled);
/* Execute one core-1 instruction, or report WAITING_EVENT while held in reset. */
rp2040_status rp2040_step_core1(rp2040 *chip);
/* Advance the timer by externally supplied microsecond ticks. */
rp2040_status rp2040_advance_time(rp2040 *chip, uint64_t microseconds);
void rp2040_flush_deferred_rtc(rp2040 *chip);
/* Advance automatic SSI transfers by externally supplied SSI input clock cycles. */
rp2040_status rp2040_advance_ssi(rp2040 *chip, uint64_t cycles);
/* Advance the SIO divider by externally supplied system clock cycles. */
rp2040_status rp2040_advance_divider(rp2040 *chip, uint64_t cycles);
/* Advance opt-in PWM counters by supplied system cycles. Fractional divider
 * timing is averaged, not a cycle-accurate sigma-delta model. */
rp2040_status rp2040_advance_pwm(rp2040 *chip, uint64_t cycles);
/* Perform one externally scheduled byte transfer for a supported SPI DMA
 * channel. Call only when its peripheral request is known to be asserted. */
rp2040_status rp2040_dma_transfer_byte(rp2040 *chip, unsigned channel);
/* Approximate SPI DMA pacing: at most one byte per active channel per supplied
 * cycle, whenever its FIFO is ready. This is not a DREQ or arbitration model. */
rp2040_status rp2040_dma_advance_spi_approx(rp2040 *chip, uint64_t cycles);
/* Supply RUNNING and COUNT (0..511); configuration changes and chip reset invalidate them. */
rp2040_status rp2040_set_watchdog_tick_status(rp2040 *chip, bool running, unsigned count);
rp2040_status rp2040_set_rtc_active(rp2040 *chip, bool active);
rp2040_status rp2040_set_rtc_calendar(rp2040 *chip, uint32_t date, uint32_t time);
/* Complete a pending RTC load with externally supplied calendar values. */
rp2040_status rp2040_complete_rtc_load(rp2040 *chip, uint32_t date, uint32_t time);
rp2040_status rp2040_set_gpio_inputs(rp2040 *chip, uint32_t levels);
/* Assume GPIO interrupts are inactive; only acknowledgments and writes that
 * keep PROC0 GPIO interrupts disabled are accepted. */
/* Assume core 1 is dormant; expose only its PSM force-off control.
 * Core-1 execution, boot handshake, and mailbox behavior are not modeled. */
rp2040_status rp2040_set_experimental_core1_dormant(rp2040 *chip, bool enabled);
/* Inspect and complete queued master SPI frames. The caller supplies the input
 * and determines transfer completion; the SPI timing is not modeled. */
rp2040_status rp2040_spi_peek(rp2040 *chip, unsigned spi, uint16_t *output);
rp2040_status rp2040_spi_exchange(rp2040 *chip, unsigned spi, uint16_t input);
rp2040_status rp2040_send_event(rp2040 *chip);
/* Supply a one-hot SELECTED value or zero; control changes and chip reset invalidate it. */
rp2040_status rp2040_set_clock_selected(rp2040 *chip, rp2040_clock clock, uint32_t selected);
uint64_t rp2040_clock_frequency_hz(const rp2040 *chip, rp2040_clock clock);
uint64_t rp2040_clock_cycles_per_step(const rp2040 *chip, rp2040_clock clock);
/* Supply XOSC STABLE, BADWRITE and ENABLED bits; configuration changes and reset invalidate them. */
rp2040_status rp2040_set_xosc_status(rp2040 *chip, uint32_t status);
/* Supply the ROSC output bit for test injection; reset restores PRNG behavior. No entropy is generated. */
rp2040_status rp2040_set_rosc_random_bit(rp2040 *chip, bool bit);
/* Supply PLL lock status; changes to PLL configuration invalidate it. */
rp2040_status rp2040_set_pll_locked(rp2040 *chip, rp2040_pll pll, bool locked);
/* Supply all physical QSPI levels in SCLK, SS, SD0, SD1, SD2, SD3 bit order. */
rp2040_status rp2040_set_qspi_inputs(rp2040 *chip, uint32_t levels);
rp2040_status rp2040_read32(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_write32(rp2040 *chip, uint32_t address, uint32_t value);

#endif
