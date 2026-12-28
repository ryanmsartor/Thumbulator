// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "probe.h"
#include "display.h"
#include "py/bc.h"
#include "py/compile.h"
#include "py/gc.h"
#include "py/runtime.h"
#include "py/stackctrl.h"

#if MICROPY_PY_THREAD
#error "checkpoint suspension probe requires its single-threaded variant"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static void error_print(void *context, const char *text, size_t length)
{
    (void)context;
    fwrite(text, 1, length, stderr);
}

const mp_print_t mp_stderr_print = { NULL, error_print };

void nlr_jump_fail(void *value)
{
    (void)value;
    fputs("Fatal uncaught MicroPython exception\n", stderr);
    abort();
}

static mp_code_state_t *compile_source(const char *source)
{
    qstr name = qstr_from_str("<checkpoint-probe>");
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, source, strlen(source), false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_obj_t function = mp_compile(&tree, name, false);
    return mp_obj_fun_bc_prepare_codestate(function, 0, 0, NULL);
}

static int run_probe(const char *source, const char *counter, bool expect_nested, bool expect_deferred)
{
    mp_code_state_t *root = compile_source(source);
    mp_code_state_t *volatile suspended;
    mp_vm_return_kind_t result;
    mp_int_t last_value = -1;
    unsigned i;
    CHECK(root != NULL);
    suspended = root;
    for (i = 0; i < 5; ++i) {
        checkpoint_probe_arm();
        result = mp_execute_bytecode(suspended, MP_OBJ_NULL);
        CHECK(result == MP_VM_RETURN_YIELD);
        suspended = checkpoint_probe_state();
        CHECK(suspended != NULL);
        CHECK((suspended->prev != NULL) == expect_nested);
        CHECK((checkpoint_probe_deferred() != 0) == (i == 0 && expect_deferred));
        {
            mp_int_t value = mp_obj_get_int(mp_load_global(qstr_from_str(counter)));
            CHECK(value >= last_value && value <= 3);
            last_value = value;
        }
        gc_collect();
    }
    CHECK(last_value > 0);
    result = mp_execute_bytecode(suspended, MP_OBJ_NULL);
    CHECK(result == MP_VM_RETURN_NORMAL);
    CHECK(mp_obj_get_int(mp_load_global(qstr_from_str("result"))) == 42);
    checkpoint_probe_clear();
    return 0;
}

static bool request_at_display(void *context, const thumby_framebuffer *buffer)
{
    unsigned *frames = context;
    if ((buffer->pixels[0] & 1) == 0) return false;
    ++*frames;
    checkpoint_probe_arm();
    return true;
}

static int run_display_probe(void)
{
    static const char source[] =
        "import thumby\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n"
        "stage = 1\n"
        "while stage < 4:\n"
        "    stage += 1\n"
        "result = stage + 38\n";
    thumby_framebuffer framebuffer = { 0 };
    unsigned frames = 0;
    tetracheilostoma_config config = { .framebuffer = &framebuffer, .present = request_at_display,
                                         .context = &frames };
    mp_code_state_t *volatile state;
    mp_vm_return_kind_t result;
    tetracheilostoma_display_register(&config);
    state = compile_source(source);
    CHECK(state != NULL);
    result = mp_execute_bytecode(state, MP_OBJ_NULL);
    CHECK(result == MP_VM_RETURN_YIELD && frames == 1);
    state = checkpoint_probe_state();
    CHECK(state != NULL && state->prev == NULL);
    CHECK(mp_obj_get_int(mp_load_global(qstr_from_str("stage"))) == 1);
    gc_collect();
    result = mp_execute_bytecode(state, MP_OBJ_NULL);
    CHECK(result == MP_VM_RETURN_NORMAL && frames == 1);
    CHECK(mp_obj_get_int(mp_load_global(qstr_from_str("result"))) == 42);
    checkpoint_probe_clear();
    tetracheilostoma_display_detach();
    return 0;
}

static int run_pending_exception_probe(void)
{
    static const char source[] =
        "handled = False\n"
        "try:\n"
        "    while True:\n"
        "        pass\n"
        "except KeyboardInterrupt:\n"
        "    handled = True\n"
        "n = 0\n"
        "while n < 3:\n"
        "    n += 1\n"
        "result = 42\n";
    mp_code_state_t *volatile state = compile_source(source);
    mp_vm_return_kind_t result;
    CHECK(state != NULL);
    checkpoint_probe_arm();
    mp_sched_keyboard_interrupt();
    result = mp_execute_bytecode(state, MP_OBJ_NULL);
    CHECK(result == MP_VM_RETURN_YIELD);
    state = checkpoint_probe_state();
    CHECK(state != NULL);
    result = mp_execute_bytecode(state, MP_OBJ_NULL);
    CHECK(result == MP_VM_RETURN_NORMAL);
    CHECK(mp_obj_is_true(mp_load_global(qstr_from_str("handled"))));
    CHECK(mp_obj_get_int(mp_load_global(qstr_from_str("result"))) == 42);
    checkpoint_probe_clear();
    return 0;
}

static int run_no_boundary_probe(void)
{
    mp_code_state_t *state = compile_source("result = 42\n");
    CHECK(state != NULL);
    checkpoint_probe_arm();
    CHECK(mp_execute_bytecode(state, MP_OBJ_NULL) == MP_VM_RETURN_NORMAL);
    CHECK(checkpoint_probe_state() == NULL);
    checkpoint_probe_clear();
    return 0;
}

int main(void)
{
    static const char nested[] =
        "result = 0\n"
        "steps = []\n"
        "def inner():\n"
        "    global result\n"
        "    n = 0\n"
        "    try:\n"
        "        while n < 4:\n"
        "            n += 1\n"
        "            steps.append(n)\n"
        "            result = n\n"
        "        raise ValueError()\n"
        "    except ValueError:\n"
        "        assert steps == [1, 2, 3, 4]\n"
        "        result = n + 38\n"
        "def outer():\n"
        "    inner()\n"
        "outer()\n";
    static const char generator[] =
        "def gen():\n"
        "    n = 0\n"
        "    while n < 3:\n"
        "        n += 1\n"
        "    yield n\n"
        "value = next(gen())\n"
        "steps = []\n"
        "n = 0\n"
        "while n < 3:\n"
        "    n += 1\n"
        "    steps.append(n)\n"
        "assert steps == [1, 2, 3]\n"
        "result = value + n + 36\n";
    void *heap = malloc(2 * 1024 * 1024);
    CHECK(heap != NULL);
    mp_stack_ctrl_init();
    mp_stack_set_limit(40000 * (sizeof(void *) / 4));
    gc_init(heap, (char *)heap + 2 * 1024 * 1024);
    mp_init();
    CHECK(run_probe(nested, "result", true, false) == 0);
    CHECK(run_probe(generator, "n", false, true) == 0);
    CHECK(run_display_probe() == 0);
    CHECK(run_pending_exception_probe() == 0);
    CHECK(run_no_boundary_probe() == 0);
    mp_deinit();
    free(heap);
    return 0;
}
