// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_JIT_MEMORY_H
#define THUMBULATOR_JIT_MEMORY_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    void *address;
    size_t capacity;
    size_t mapping_size;
    size_t used;
    bool executable;
} rp2040_jit_code;

size_t rp2040_jit_page_size(void);

/* Reserve a writable code area. It must be sealed before it can be executed. */
bool rp2040_jit_code_create(rp2040_jit_code *code, size_t capacity);
void *rp2040_jit_code_emit(rp2040_jit_code *code, const void *bytes, size_t size);
/* Change the whole allocation from writable to executable, never both. */
bool rp2040_jit_code_seal(rp2040_jit_code *code);
void rp2040_jit_code_destroy(rp2040_jit_code *code);

#endif
