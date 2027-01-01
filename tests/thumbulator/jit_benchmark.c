// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "rp2040_internal.h"
#include "jit.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

enum { BATCH_INSTRUCTIONS = 32, BATCHES_PER_SAMPLE = 200000, SAMPLE_COUNT = 3 };

static uint8_t rom[RP2040_BOOTROM_SIZE];
static rp2040 interpreter;
static rp2040 jit;

static void put16(unsigned address, uint16_t value)
{
    rom[address] = (uint8_t)value;
    rom[address + 1] = (uint8_t)(value >> 8);
}

static void put32(unsigned address, uint32_t value)
{
    put16(address, (uint16_t)value);
    put16(address + 2, (uint16_t)(value >> 16));
}

static uint64_t now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static void sort_samples(uint64_t samples[SAMPLE_COUNT]);

static int run_sample(rp2040 *chip, bool budgeted, uint64_t *elapsed_ns)
{
    uint64_t start = now_ns();
    size_t i;
    for (i = 0; i < BATCHES_PER_SAMPLE; ++i) {
        chip->cpu.registers[15] = 0x100;
        if (budgeted) {
            uint64_t cycles;
            unsigned stall = 0;
            size_t jit_cycles = 0;
            if (chip->jit_enabled &&
                rp2040_jit_try_cycle_block(chip, BATCH_INSTRUCTIONS, &jit_cycles))
                cycles = jit_cycles;
            else if (rp2040_step_budgeted(chip, BATCH_INSTRUCTIONS, &cycles, &stall) != RP2040_OK)
                return 1;
            if (cycles != BATCH_INSTRUCTIONS || stall != 0) return 1;
        } else {
            size_t steps = 0;
            if (rp2040_step_batch(chip, BATCH_INSTRUCTIONS, &steps) != RP2040_OK ||
                steps != BATCH_INSTRUCTIONS) return 1;
        }
    }
    *elapsed_ns = now_ns() - start;
    return 0;
}

static int benchmark_workload(const char *name, const uint16_t program[BATCH_INSTRUCTIONS])
{
    uint64_t interpreter_samples[SAMPLE_COUNT], jit_samples[SAMPLE_COUNT];
    uint64_t budget_interpreter_samples[SAMPLE_COUNT], budget_jit_samples[SAMPLE_COUNT];
    unsigned i;
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    for (i = 0; i < BATCH_INSTRUCTIONS; ++i)
        put16(0x100 + i * 2, program[i]);
    if (rp2040_init(&interpreter, rom, sizeof(rom)) != RP2040_OK ||
        rp2040_init(&jit, rom, sizeof(rom)) != RP2040_OK ||
        rp2040_set_jit_enabled(&jit, true) != RP2040_OK) return 1;
    {
        uint64_t warmup;
        if (run_sample(&jit, false, &warmup) != 0 ||
            run_sample(&jit, true, &warmup) != 0) goto failed;
    }
    for (i = 0; i < SAMPLE_COUNT; ++i) {
        if (run_sample(&interpreter, false, &interpreter_samples[i]) != 0 ||
            run_sample(&jit, false, &jit_samples[i]) != 0 ||
            run_sample(&interpreter, true, &budget_interpreter_samples[i]) != 0 ||
            run_sample(&jit, true, &budget_jit_samples[i]) != 0) goto failed;
    }
    sort_samples(interpreter_samples);
    sort_samples(jit_samples);
    sort_samples(budget_interpreter_samples);
    sort_samples(budget_jit_samples);
    printf("workload=%s instructions_per_sample=%u interpreter_median_ms=%.3f "
           "jit_median_ms=%.3f speedup=%.3fx\n",
           name, BATCH_INSTRUCTIONS * BATCHES_PER_SAMPLE,
           interpreter_samples[1] / 1e6, jit_samples[1] / 1e6,
           (double)interpreter_samples[1] / (double)jit_samples[1]);
    printf("workload=%s instructions_per_sample=%u budget_interpreter_median_ms=%.3f "
           "budget_jit_median_ms=%.3f budget_speedup=%.3fx\n",
           name, BATCH_INSTRUCTIONS * BATCHES_PER_SAMPLE,
           budget_interpreter_samples[1] / 1e6, budget_jit_samples[1] / 1e6,
           (double)budget_interpreter_samples[1] / (double)budget_jit_samples[1]);
    rp2040_jit_destroy(&jit);
    return 0;
failed:
    fputs("JIT benchmark execution failed\n", stderr);
    rp2040_jit_destroy(&jit);
    return 1;
}

static void sort_samples(uint64_t samples[SAMPLE_COUNT])
{
    unsigned i, j;
    for (i = 0; i < SAMPLE_COUNT; ++i)
        for (j = i + 1; j < SAMPLE_COUNT; ++j)
            if (samples[j] < samples[i]) {
                uint64_t temp = samples[i];
                samples[i] = samples[j];
                samples[j] = temp;
            }
}

int main(void)
{
    uint16_t movs[BATCH_INSTRUCTIONS], high_mov[BATCH_INSTRUCTIONS], mixed[BATCH_INSTRUCTIONS];
    unsigned i;
    for (i = 0; i < BATCH_INSTRUCTIONS; ++i) {
        unsigned destination = i % 15u;
        unsigned source = (i + 1u) % 15u;
        movs[i] = (uint16_t)(0x2000u | ((i & 7u) << 8) | ((i * 7u) & 0xffu));
        high_mov[i] = (uint16_t)(0x4600u | ((destination & 8u) << 4) |
                                 (source << 3) | (destination & 7u));
        mixed[i] = (i & 1u) ? high_mov[i] : movs[i];
    }
    if (benchmark_workload("32_MOVS", movs) != 0 ||
        benchmark_workload("32_high_MOV", high_mov) != 0 ||
        benchmark_workload("mixed_MOVS_high_MOV", mixed) != 0) return 1;
    return 0;
}
