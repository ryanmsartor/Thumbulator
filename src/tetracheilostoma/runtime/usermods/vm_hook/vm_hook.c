// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vm_hook.h"
#include "py/runtime.h"

static thumbulator_vm_poll_fn active_poll;
static thumbulator_vm_timer_poll_fn active_timer_poll;
static void *active_context;
static bool interrupted;

void thumbulator_vm_set_poll(thumbulator_vm_poll_fn poll, void *context)
{
    active_poll = poll;
    active_context = context;
    interrupted = false;
}

void thumbulator_vm_set_timer_poll(thumbulator_vm_timer_poll_fn poll)
{
    active_timer_poll = poll;
}

bool thumbulator_vm_interrupted(void)
{
    return interrupted;
}

void thumbulator_vm_poll(void)
{
    if (active_timer_poll != NULL) active_timer_poll();
    if (active_poll != NULL && !active_poll(active_context)) {
        interrupted = true;
        mp_sched_keyboard_interrupt();
    }
}
