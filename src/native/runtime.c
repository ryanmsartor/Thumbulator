// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include "buttons.h"
#include "display.h"
#include "sprite.h"
#include "usermods/vm_hook/vm_hook.h"
#include "extmod/vfs.h"
#include "extmod/vfs_posix.h"

#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "py/compile.h"
#include "py/gc.h"
#include "py/runtime.h"
#include "py/stackctrl.h"

static atomic_flag runtime_busy = ATOMIC_FLAG_INIT;

static bool fonts_valid(const thumbulator_native_config *config)
{
    size_t i, j;
    if (config->font_count != 0 && config->fonts == NULL) return false;
    for (i = 0; i < config->font_count; ++i) {
        const thumbulator_native_font *font = &config->fonts[i];
        if (font->path == NULL || font->path[0] == '\0' || font->data == NULL || font->length == 0)
            return false;
        for (j = 0; j < i; ++j)
            if (strcmp(font->path, config->fonts[j].path) == 0) return false;
    }
    return true;
}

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

thumbulator_native_status thumbulator_native_run_source(const thumbulator_native_config *config,
                                                        const char *name, const char *source,
                                                        size_t length)
{
    enum { HEAP_SIZE = 2 * 1024 * 1024 };
    thumbulator_native_status status = THUMBULATOR_NATIVE_OK;
    void *heap;
    nlr_buf_t nlr;
    if (config == NULL || config->framebuffer == NULL || name == NULL || name[0] == '\0' ||
        source == NULL || memchr(source, '\0', length) != NULL ||
        (config->default_font == NULL ? config->default_font_length != 0 :
         config->default_font_length == 0 || config->default_font_length % 5 != 0) ||
        !fonts_valid(config))
        return THUMBULATOR_NATIVE_INVALID_ARGUMENT;
    if (atomic_flag_test_and_set_explicit(&runtime_busy, memory_order_acquire))
        return THUMBULATOR_NATIVE_BUSY;
    heap = malloc(HEAP_SIZE);
    if (heap == NULL) {
        atomic_flag_clear_explicit(&runtime_busy, memory_order_release);
        return THUMBULATOR_NATIVE_OUT_OF_MEMORY;
    }
    mp_stack_ctrl_init();
    mp_stack_set_limit(40000 * (sizeof(void *) / 4));
    gc_init(heap, (char *)heap + HEAP_SIZE);
    mp_init();
    thumbulator_vm_set_poll(config->poll, config->context);
    if (nlr_push(&nlr) == 0) {
        if (config->allow_host_filesystem) {
            mp_obj_t mount_args[] = {
                mp_type_vfs_posix.make_new(&mp_type_vfs_posix, 0, 0, NULL),
                MP_OBJ_NEW_QSTR(MP_QSTR__slash_)
            };
            mp_vfs_mount(2, mount_args, (mp_map_t *)&mp_const_empty_map);
            MP_STATE_VM(vfs_cur) = MP_STATE_VM(vfs_mount_table);
        }
        thumbulator_native_display_register(config);
        thumbulator_native_buttons_register(config);
        thumbulator_native_sprite_register();
        qstr source_name = qstr_from_str(name);
        mp_lexer_t *lexer = mp_lexer_new_from_str_len(source_name, source, length, false);
        mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
        mp_obj_t code = mp_compile(&tree, source_name, false);
        mp_call_function_0(code);
        nlr_pop();
    } else {
        mp_obj_t exception = MP_OBJ_FROM_PTR(nlr.ret_val);
        if (!thumbulator_vm_interrupted() ||
            !mp_obj_is_subclass_fast(MP_OBJ_FROM_PTR(mp_obj_get_type(exception)),
                                     MP_OBJ_FROM_PTR(&mp_type_KeyboardInterrupt))) {
            mp_obj_print_exception(&mp_stderr_print, exception);
            status = THUMBULATOR_NATIVE_EXCEPTION;
        }
    }
    if (status == THUMBULATOR_NATIVE_OK && thumbulator_vm_interrupted())
        status = THUMBULATOR_NATIVE_INTERRUPTED;
    thumbulator_vm_set_poll(NULL, NULL);
    thumbulator_native_display_detach();
    thumbulator_native_buttons_detach();
    mp_deinit();
    free(heap);
    atomic_flag_clear_explicit(&runtime_busy, memory_order_release);
    return status;
}

thumbulator_native_status thumbulator_native_run(const thumbulator_native_config *config, const char *source)
{
    if (source == NULL) return THUMBULATOR_NATIVE_INVALID_ARGUMENT;
    return thumbulator_native_run_source(config, "<thumbulator>", source, strlen(source));
}
