// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "probe.h"
#include "py/bc.h"
#include "py/runtime.h"

static unsigned depth;
static unsigned deferred;
static bool armed;
static mp_code_state_t *suspended;

mp_vm_return_kind_t checkpoint_probe_execute_inner(mp_code_state_t *state, mp_obj_t exception);

mp_vm_return_kind_t mp_execute_bytecode(mp_code_state_t *state, mp_obj_t exception)
{
    mp_vm_return_kind_t result;
    ++depth;
    result = checkpoint_probe_execute_inner(state, exception);
    --depth;
    return result;
}

void checkpoint_probe_arm(void)
{
    armed = true;
    deferred = 0;
}

bool checkpoint_probe_should_suspend(void)
{
    if (!armed) return false;
    if (depth == 1) return true;
    ++deferred;
    return false;
}

void checkpoint_probe_record(mp_code_state_t *state)
{
    suspended = state;
    armed = false;
}

mp_code_state_t *checkpoint_probe_state(void)
{
    return suspended;
}

unsigned checkpoint_probe_deferred(void)
{
    return deferred;
}

void checkpoint_probe_clear(void)
{
    suspended = NULL;
    armed = false;
}
