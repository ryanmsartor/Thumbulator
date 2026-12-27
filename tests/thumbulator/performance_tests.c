// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t flash[RP2040_FLASH_SIZE];

static void put32(uint32_t address, uint32_t value)
{
    rom[address] = (uint8_t)value;
    rom[address + 1] = (uint8_t)(value >> 8);
    rom[address + 2] = (uint8_t)(value >> 16);
    rom[address + 3] = (uint8_t)(value >> 24);
}

static void put16(uint32_t address, uint16_t value)
{
    rom[address] = (uint8_t)value;
    rom[address + 1] = (uint8_t)(value >> 8);
}

static uint64_t monotonic_nanoseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static int run_workload(const char *name, const uint16_t *program, size_t halfwords,
                        bool multicore, bool core1_dormant, bool alarm_armed)
{
    const size_t iterations = 20;
    static thumby_machine machine;
    thumby_machine_status status;
    rp2040_status write_status;
    thumby_machine_timing timing = { 1, 2, 1 };
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    thumby_machine_performance performance;
#endif
    uint64_t start, elapsed;
    size_t completed, i;

    memset(rom, 0, sizeof(rom));
    memset(flash, 0, sizeof(flash));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    for (i = 0; i < halfwords; ++i) put16(0x100 + 2 * i, program[i]);

    status = thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash));
    if (status != THUMBY_MACHINE_OK) {
        fprintf(stderr, "machine init failed: %d\n", status);
        return 1;
    }
    if (multicore) {
        status = thumby_machine_configure_board(&machine);
        if (status != THUMBY_MACHINE_OK) {
            fprintf(stderr, "machine board setup failed: %d\n", status);
            return 1;
        }
        if (core1_dormant) {
            write_status = rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x2004,
                                          0x10000u);
            if (write_status != RP2040_OK) {
                fprintf(stderr, "core1 dormant setup failed: %d\n", write_status);
                return 1;
            }
        } else {
            write_status = rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004,
                                          0x10000u);
            if (write_status != RP2040_OK) {
                fprintf(stderr, "core1 active setup failed: %d\n", write_status);
                return 1;
            }
            write_status = rp2040_write32(&machine.chip, RP2040_SRAM_BASE,
                                          UINT32_C(0xe7fee7fe));
            if (write_status != RP2040_OK) {
                fprintf(stderr, "core1 loop setup failed: %d\n", write_status);
                return 1;
            }
            machine.chip.core1.registers[15] = RP2040_SRAM_BASE;
        }
    }
    if (alarm_armed) {
        if (rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) != RP2040_OK ||
            rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x10, UINT32_MAX) != RP2040_OK)
            return 1;
    }
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    thumby_machine_reset_performance(&machine);
#endif
    start = monotonic_nanoseconds();
    for (i = 0; i < iterations; ++i) {
        status = thumby_machine_run(&machine, 50000, 0, &timing, &completed);
        if (status != THUMBY_MACHINE_OK || completed != 50000) {
            fprintf(stderr, "machine run failed: %d\n", status);
            return 1;
        }
    }
    elapsed = monotonic_nanoseconds() - start;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    performance = thumby_machine_get_performance(&machine);
    if (core1_dormant && performance.core1_steps != 0) {
        fprintf(stderr, "dormant core1 unexpectedly executed %llu steps\n",
                (unsigned long long)performance.core1_steps);
        return 1;
    }
    if (multicore && !core1_dormant && performance.core1_steps == 0) {
        fprintf(stderr, "active core1 did not execute\n");
        return 1;
    }
    printf("%s iterations=%zu elapsed_ns=%llu cpu_steps=%llu cpu_instructions=%llu "
           "core1_steps=%llu waiting_steps=%llu clock_advances=%llu "
           "ssi_advances=%llu divider_advances=%llu pwm_advances=%llu "
           "timer_advances=%llu dma_advances=%llu "
           "display_polls=%llu display_poll_idle=%llu\n",
           name, iterations, (unsigned long long)elapsed,
           (unsigned long long)performance.cpu_steps,
           (unsigned long long)performance.cpu_instructions,
           (unsigned long long)performance.core1_steps,
           (unsigned long long)performance.waiting_steps,
           (unsigned long long)performance.clock_advances,
           (unsigned long long)performance.ssi_advances,
           (unsigned long long)performance.divider_advances,
           (unsigned long long)performance.pwm_advances,
           (unsigned long long)performance.timer_advances,
           (unsigned long long)performance.dma_advances,
           (unsigned long long)performance.display_polls,
           (unsigned long long)performance.display_poll_idle);
#else
    printf("%s iterations=%zu elapsed_ns=%llu\n", name, iterations, (unsigned long long)elapsed);
#endif
    return 0;
}

int main(void)
{
    static const uint16_t branch_loop[] = { 0xe7fe };
    static const uint16_t mixed_loop[] = {
        0x2001, /* MOVS r0, #1 */
        0x2102, /* MOVS r1, #2 */
        0x1840, /* ADDS r0, r0, r1 */
        0x4088, /* LSLS r0, r1 */
        0x4680, /* MOV r8, r0 */
        0x4642, /* MOV r2, r8 */
        0x2a0c, /* CMP r2, #12 */
        0xd0f7, /* BEQ back to 0x100 */
        0xde00  /* Fault if the branch falls through. */
    };
    unsigned slice_index;
    size_t slice_sum = 0;
    for (slice_index = 0; slice_index < 800; ++slice_index) {
        size_t slice = (slice_index + 1u) * 50000u / 800u -
                       slice_index * 50000u / 800u;
        slice_sum += slice;
    }
    if (slice_sum != 50000u) return 1;
    if (run_workload("synthetic-single-core", branch_loop, 1, false, false, false) != 0) return 1;
    if (run_workload("synthetic-dormant-core1", branch_loop, 1, true, true, false) != 0) return 1;
    if (run_workload("synthetic-active-core1", branch_loop, 1, true, false, false) != 0) return 1;
    if (run_workload("synthetic-mixed-thumb", mixed_loop,
                     sizeof(mixed_loop) / sizeof(mixed_loop[0]), false, false, false) != 0) return 1;
    if (run_workload("synthetic-armed-timer", mixed_loop,
                     sizeof(mixed_loop) / sizeof(mixed_loop[0]), false, false, true) != 0) return 1;
    return 0;
}
