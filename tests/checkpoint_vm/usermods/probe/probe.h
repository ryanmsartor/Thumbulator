// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT

/*
 * The VM suspension sequence is adapted from MicroPython's py/vm.c.
 * Copyright (c) 2013-2019 Damien P. George
 * Copyright (c) 2014-2015 Paul Sokolovsky
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#ifndef THUMBULATOR_TEST_CHECKPOINT_VM_PROBE_H
#define THUMBULATOR_TEST_CHECKPOINT_VM_PROBE_H

#include <stdbool.h>

struct _mp_code_state_t;
void checkpoint_probe_arm(void);
bool checkpoint_probe_should_suspend(void);
void checkpoint_probe_record(struct _mp_code_state_t *state);
struct _mp_code_state_t *checkpoint_probe_state(void);
unsigned checkpoint_probe_deferred(void);
void checkpoint_probe_clear(void);

#define MICROPY_WRAP_MP_EXECUTE_BYTECODE(f) checkpoint_probe_execute_inner
#define MICROPY_VM_HOOK_LOOP do { \
    if (MP_STATE_THREAD(mp_pending_exception) == MP_OBJ_NULL && checkpoint_probe_should_suspend()) { \
        code_state->ip = ip; \
        code_state->sp = sp; \
        code_state->exc_sp_idx = MP_CODE_STATE_EXC_SP_IDX_FROM_PTR(exc_stack, exc_sp); \
        checkpoint_probe_record(code_state); \
        nlr_pop(); \
        FRAME_LEAVE(); \
        return MP_VM_RETURN_YIELD; \
    } \
} while (0);

#endif
