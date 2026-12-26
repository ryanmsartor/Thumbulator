// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_VM_HOOK_H
#define TETRACHEILOSTOMA_VM_HOOK_H

#include <stdbool.h>

typedef bool (*thumbulator_vm_poll_fn)(void *context);
typedef void (*thumbulator_vm_timer_poll_fn)(void);

void thumbulator_vm_poll(void);
void thumbulator_vm_set_poll(thumbulator_vm_poll_fn poll, void *context);
void thumbulator_vm_set_timer_poll(thumbulator_vm_timer_poll_fn poll);
bool thumbulator_vm_interrupted(void);

#define MICROPY_VM_HOOK_LOOP thumbulator_vm_poll();

#endif
