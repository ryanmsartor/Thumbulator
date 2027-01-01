// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include "buttons.h"
#include "audio.h"
#include "display.h"
#include "sprite.h"
#include "machine_compat.h"
#include "hardware_compat.h"
#include "source_compat.h"
#include "grayscale_compat.h"
#include "link.h"
#include "random_compat.h"
#include "font_assets.h"
#include "usermods/vm_hook/vm_hook.h"
#include "extmod/vfs.h"
#include "extmod/vfs_posix.h"

#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "py/compile.h"
#include "py/gc.h"
#include "py/objlist.h"
#include "py/runtime.h"
#include "py/stackctrl.h"
#if MICROPY_PY_THREAD
#include "mpthreadport.h"
#endif

void tetracheilostoma_viper_register(bool expose_emulator_module);
void tetracheilostoma_saves_register(const char *filesystem_root, bool storage_available);
void tetracheilostoma_ssd1306_compat_register(void);
void tetracheilostoma_ssd1306grey_compat_register(void);
void tetracheilostoma_dualplane_register(void);
void tetracheilostoma_polysynth_register(const tetracheilostoma_config *config);
void tetracheilostoma_polysynth_detach(void);

static atomic_flag runtime_busy = ATOMIC_FLAG_INIT;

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

tetracheilostoma_status tetracheilostoma_run_source(const tetracheilostoma_config *config,
                                                        const char *name, const char *source,
                                                        size_t length)
{
    enum { HEAP_SIZE = 2 * 1024 * 1024 };
    tetracheilostoma_status status = TETRACHEILOSTOMA_OK;
    void *heap;
    char *compatible_source;
    size_t fonts_size, compatible_length;
    nlr_buf_t nlr;
    if (config == NULL || config->framebuffer == NULL || name == NULL || name[0] == '\0' ||
        source == NULL || memchr(source, '\0', length) != NULL ||
        (config->default_font == NULL ? config->default_font_length != 0 :
         config->default_font_length == 0 || config->default_font_length % 5 != 0) ||
        !tetracheilostoma_fonts_size(config->fonts, config->font_count, &fonts_size))
        return TETRACHEILOSTOMA_INVALID_ARGUMENT;
    if (atomic_flag_test_and_set_explicit(&runtime_busy, memory_order_acquire))
        return TETRACHEILOSTOMA_BUSY;
    compatible_source = tetracheilostoma_source_strip_emit_decorators(source, length, &compatible_length);
    if (compatible_source == NULL) {
        atomic_flag_clear_explicit(&runtime_busy, memory_order_release);
        return TETRACHEILOSTOMA_OUT_OF_MEMORY;
    }
    heap = malloc(HEAP_SIZE);
    if (heap == NULL) {
        free(compatible_source);
        atomic_flag_clear_explicit(&runtime_busy, memory_order_release);
        return TETRACHEILOSTOMA_OUT_OF_MEMORY;
    }
    do {
        status = TETRACHEILOSTOMA_OK;
#if MICROPY_PY_THREAD
        mp_thread_init();
#endif
        tetracheilostoma_random_seed(config->random_seed);
        mp_stack_ctrl_init();
        mp_stack_set_limit(40000 * (sizeof(void *) / 4));
        gc_init(heap, (char *)heap + HEAP_SIZE);
        mp_init();
        thumbulator_vm_set_poll(config->poll, config->context);
        thumbulator_vm_set_timer_poll(tetracheilostoma_machine_compat_poll);
        tetracheilostoma_machine_compat_set_audio(config->play_tone, config->stop_tone,
                                                  config->pwm_sample, config->context);
        if (nlr_push(&nlr) == 0) {
            if (config->filesystem_root != NULL) {
                mp_obj_t root = mp_obj_new_str(config->filesystem_root, strlen(config->filesystem_root));
                mp_obj_t mount_args[] = {
                    mp_type_vfs_posix.make_new(&mp_type_vfs_posix, 1, 0, &root),
                    MP_OBJ_NEW_QSTR(MP_QSTR__slash_)
                };
                mp_vfs_mount(2, mount_args, (mp_map_t *)&mp_const_empty_map);
                MP_STATE_VM(vfs_cur) = MP_STATE_VM(vfs_mount_table);
            } else if (config->allow_host_filesystem) {
                mp_obj_t mount_args[] = {
                    mp_type_vfs_posix.make_new(&mp_type_vfs_posix, 0, 0, NULL),
                    MP_OBJ_NEW_QSTR(MP_QSTR__slash_)
                };
                mp_vfs_mount(2, mount_args, (mp_map_t *)&mp_const_empty_map);
                MP_STATE_VM(vfs_cur) = MP_STATE_VM(vfs_mount_table);
            }
            /* The Unix port does not reset sys.path in mp_init. Its old
             * entries belong to the previous VM heap after a restart. */
            mp_obj_list_init(MP_OBJ_TO_PTR(mp_sys_path), 0);
            mp_obj_list_append(mp_sys_path, MP_OBJ_NEW_QSTR(MP_QSTR_));
            mp_obj_list_append(mp_sys_path, MP_OBJ_NEW_QSTR(qstr_from_str("/lib")));
            if (config->filesystem_import_path != NULL) {
                mp_obj_list_append(mp_sys_path, mp_obj_new_str(config->filesystem_import_path,
                                                               strlen(config->filesystem_import_path)));
            }
            tetracheilostoma_viper_register(!config->hide_emulator_module);
            tetracheilostoma_machine_compat_register(config);
            tetracheilostoma_display_register(config);
            tetracheilostoma_buttons_register(config);
            tetracheilostoma_hardware_compat_register();
            tetracheilostoma_audio_register(config);
            tetracheilostoma_sprite_register();
            tetracheilostoma_link_register(config);
            tetracheilostoma_saves_register(config->filesystem_root, config->filesystem_root != NULL || config->allow_host_filesystem);
            tetracheilostoma_grayscale_compat_register();
            tetracheilostoma_ssd1306_compat_register();
            if (config->polysynth_compat)
                tetracheilostoma_polysynth_register(config);
            if (config->ssd1306grey_compat)
                tetracheilostoma_ssd1306grey_compat_register();
            if (config->dualplane_compat)
                tetracheilostoma_dualplane_register();
            qstr source_name = qstr_from_str(name);
            mp_lexer_t *lexer = mp_lexer_new_from_str_len(source_name, compatible_source, compatible_length, false);
            mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
            mp_obj_t code = mp_compile(&tree, source_name, false);
            mp_call_function_0(code);
            nlr_pop();
        } else {
            mp_obj_t exception = MP_OBJ_FROM_PTR(nlr.ret_val);
            if (tetracheilostoma_machine_reset_requested()) {
                status = TETRACHEILOSTOMA_OK;
            } else if (tetracheilostoma_machine_soft_reset_requested()) {
                status = TETRACHEILOSTOMA_OK;
            } else if (!thumbulator_vm_interrupted() ||
                       !mp_obj_is_subclass_fast(MP_OBJ_FROM_PTR(mp_obj_get_type(exception)),
                                                MP_OBJ_FROM_PTR(&mp_type_KeyboardInterrupt))) {
                mp_obj_print_exception(&mp_stderr_print, exception);
                status = TETRACHEILOSTOMA_EXCEPTION;
            }
        }
        if (status == TETRACHEILOSTOMA_OK && thumbulator_vm_interrupted())
            status = TETRACHEILOSTOMA_INTERRUPTED;
        thumbulator_vm_set_poll(NULL, NULL);
        thumbulator_vm_set_timer_poll(NULL);
        tetracheilostoma_display_detach();
        tetracheilostoma_buttons_detach();
        tetracheilostoma_machine_compat_detach();
        tetracheilostoma_audio_detach();
        tetracheilostoma_polysynth_detach();
#if MICROPY_PY_THREAD
        mp_thread_deinit();
#endif
        mp_deinit();
    } while (tetracheilostoma_machine_reset_requested());
    free(heap);
    free(compatible_source);
    atomic_flag_clear_explicit(&runtime_busy, memory_order_release);
    return status;
}

tetracheilostoma_status tetracheilostoma_run(const tetracheilostoma_config *config, const char *source)
{
    if (source == NULL) return TETRACHEILOSTOMA_INVALID_ARGUMENT;
    return tetracheilostoma_run_source(config, "<thumbulator>", source, strlen(source));
}
