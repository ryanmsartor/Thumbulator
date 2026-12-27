// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "jit_memory.h"

#include <stdint.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif

size_t rp2040_jit_page_size(void)
{
#if defined(__unix__) || defined(__APPLE__)
    long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? (size_t)page : 0;
#else
    return 0;
#endif
}

bool rp2040_jit_code_create(rp2040_jit_code *code, size_t capacity)
{
#if defined(__unix__) || defined(__APPLE__)
    size_t page_size;
    size_t mapping_size;
    void *address;
    if (code == NULL || capacity == 0) return false;
    memset(code, 0, sizeof(*code));
    page_size = rp2040_jit_page_size();
    if (page_size == 0 || page_size > SIZE_MAX / 2) return false;
    if (capacity > SIZE_MAX - (page_size - 1)) return false;
    mapping_size = ((capacity + page_size - 1) / page_size) *
                   page_size;
#if defined(MAP_ANONYMOUS)
    address = mmap(NULL, mapping_size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#elif defined(MAP_ANON)
    address = mmap(NULL, mapping_size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON, -1, 0);
#else
    return false;
#endif
    if (address == MAP_FAILED) return false;
    code->address = address;
    code->capacity = capacity;
    code->mapping_size = mapping_size;
    return true;
#else
    (void)code;
    (void)capacity;
    return false;
#endif
}

void *rp2040_jit_code_emit(rp2040_jit_code *code, const void *bytes, size_t size)
{
    uint8_t *destination;
    if (code == NULL || code->address == NULL || code->executable ||
        (bytes == NULL && size != 0) || size > code->capacity - code->used)
        return NULL;
    destination = (uint8_t *)code->address + code->used;
    if (size != 0) memcpy(destination, bytes, size);
    code->used += size;
    return destination;
}

bool rp2040_jit_code_seal(rp2040_jit_code *code)
{
#if defined(__unix__) || defined(__APPLE__)
    if (code == NULL || code->address == NULL || code->executable || code->used == 0)
        return false;
    __builtin___clear_cache((char *)code->address,
                            (char *)code->address + code->used);
    if (mprotect(code->address, code->mapping_size, PROT_READ | PROT_EXEC) != 0)
        return false;
    code->executable = true;
    return true;
#else
    (void)code;
    return false;
#endif
}

void rp2040_jit_code_destroy(rp2040_jit_code *code)
{
#if defined(__unix__) || defined(__APPLE__)
    if (code != NULL && code->address != NULL) {
        munmap(code->address, code->mapping_size);
        memset(code, 0, sizeof(*code));
    }
#else
    if (code != NULL) memset(code, 0, sizeof(*code));
#endif
}
