// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_VM_HOOK_H
#define TETRACHEILOSTOMA_VM_HOOK_H

#include <stdbool.h>
#include <stdint.h>

typedef bool (*thumbulator_vm_poll_fn)(void *context);
typedef void (*thumbulator_vm_timer_poll_fn)(void);

void thumbulator_vm_poll(void);
void thumbulator_vm_set_poll(thumbulator_vm_poll_fn poll, void *context);
void thumbulator_vm_set_timer_poll(thumbulator_vm_timer_poll_fn poll);
bool thumbulator_vm_interrupted(void);

#if defined(TETRACHEILOSTOMA_VM_PROFILE)
struct _mp_obj_fun_bc_t;
enum {
    TETRACHEILOSTOMA_VM_PROFILE_CALL_ATTR,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_METHOD_LOOKUP,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_BINARY_OP,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_FUNCTION,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_METHOD,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_SUBSCR,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_MAP_LOOKUP,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_MAP_CACHE_HIT,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_MAP_CACHE_MISS,
    TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT
};
void thumbulator_vm_profile_opcode(uint8_t opcode, const struct _mp_obj_fun_bc_t *function);
void thumbulator_vm_profile_call(unsigned call_id);
void thumbulator_vm_profile_dump(void);
#define TETRACHEILOSTOMA_VM_PROFILE_CALL(id) thumbulator_vm_profile_call(id)
#else
#define TETRACHEILOSTOMA_VM_PROFILE_CALL(id) ((void)0)
#endif

#define MICROPY_VM_HOOK_LOOP thumbulator_vm_poll();

#endif
