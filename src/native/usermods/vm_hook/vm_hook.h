// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_VM_HOOK_H
#define THUMBULATOR_NATIVE_VM_HOOK_H

#include <stdbool.h>

typedef bool (*thumbulator_vm_poll_fn)(void *context);

void thumbulator_vm_poll(void);
void thumbulator_vm_set_poll(thumbulator_vm_poll_fn poll, void *context);
bool thumbulator_vm_interrupted(void);

#define MICROPY_VM_HOOK_LOOP thumbulator_vm_poll();

#endif
