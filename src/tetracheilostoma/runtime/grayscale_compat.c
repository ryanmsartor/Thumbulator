// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "grayscale_compat.h"
#include "module.h"
#include "framebuffer.h"

static mp_obj_t grayscale_sprite_factory(size_t n_args, const mp_obj_t *args)
{
    mp_obj_t sprite_type = mp_load_attr(mp_import_name(qstr_from_str("thumby"), mp_const_none,
                                                       MP_OBJ_NEW_SMALL_INT(0)),
                                        qstr_from_str("Sprite"));
    mp_obj_t bitmap = args[2];
    mp_obj_t call_args[8];
    size_t call_count = n_args;
    if (mp_obj_is_type(bitmap, &mp_type_tuple) || mp_obj_is_type(bitmap, &mp_type_list)) {
        mp_obj_t *planes;
        mp_obj_get_array_fixed_n(bitmap, 2, &planes);
        call_args[0] = args[0];
        call_args[1] = args[1];
        call_args[2] = planes[0];
        for (size_t i = 3; i < n_args; ++i) call_args[i] = args[i];
    } else {
        for (size_t i = 0; i < n_args; ++i) call_args[i] = args[i];
    }
    mp_obj_t sprite = mp_call_function_n_kw(sprite_type, call_count, 0, call_args);
    if (mp_obj_is_type(bitmap, &mp_type_tuple) || mp_obj_is_type(bitmap, &mp_type_list))
        mp_store_attr(sprite, qstr_from_str("bitmap"), bitmap);
    return sprite;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(grayscale_sprite_factory_obj, 3, 8, grayscale_sprite_factory);

static mp_obj_t grayscale_mode_noop(void)
{
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(grayscale_mode_noop_obj, grayscale_mode_noop);

static mp_obj_t grayscale_enter(void)
{
    return mp_load_attr(mp_obj_new_module(qstr_from_str("thumbyGrayscale")), qstr_from_str("display"));
}
static MP_DEFINE_CONST_FUN_OBJ_0(grayscale_enter_obj, grayscale_enter);

static mp_obj_t grayscale_exit(mp_obj_t type, mp_obj_t value, mp_obj_t traceback)
{
    (void)type; (void)value; (void)traceback;
    return mp_const_false;
}
static MP_DEFINE_CONST_FUN_OBJ_3(grayscale_exit_obj, grayscale_exit);

void tetracheilostoma_grayscale_compat_register(void)
{
    mp_obj_t thumby = mp_import_name(qstr_from_str("thumby"), mp_const_none,
                                     MP_OBJ_NEW_SMALL_INT(0));
    mp_obj_t display = mp_load_attr(thumby, qstr_from_str("display"));
    mp_obj_t panel = mp_load_attr(display, qstr_from_str("display"));
    mp_obj_t module = mp_obj_new_module(qstr_from_str("thumbyGrayscale"));

    tetracheilostoma_add_attribute(display, "buffer", mp_load_attr(panel, qstr_from_str("buffer")));
    tetracheilostoma_add_attribute(display, "shading", mp_load_attr(panel, qstr_from_str("shading")));
    tetracheilostoma_add_attribute(module, "display", display);
    {
        static const char *const names[] = { "buttonA", "buttonB", "buttonU", "buttonD", "buttonL", "buttonR" };
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
            tetracheilostoma_add_attribute(module, names[i], mp_load_attr(thumby, qstr_from_str(names[i])));
    }
    tetracheilostoma_add_attribute(module, "Sprite", MP_OBJ_FROM_PTR(&grayscale_sprite_factory_obj));
    tetracheilostoma_add_attribute(module, "BLACK", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_BLACK));
    tetracheilostoma_add_attribute(module, "WHITE", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_WHITE));
    tetracheilostoma_add_attribute(module, "DARKGRAY", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_DARKGRAY));
    tetracheilostoma_add_attribute(module, "LIGHTGRAY", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_LIGHTGRAY));

    tetracheilostoma_add_attribute(display, "show", mp_load_attr(panel, qstr_from_str("show")));
    tetracheilostoma_add_attribute(display, "__enter__", MP_OBJ_FROM_PTR(&grayscale_enter_obj));
    tetracheilostoma_add_attribute(display, "__exit__", MP_OBJ_FROM_PTR(&grayscale_exit_obj));
    tetracheilostoma_add_attribute(display, "enableGrayscale", MP_OBJ_FROM_PTR(&grayscale_mode_noop_obj));
    tetracheilostoma_add_attribute(display, "disableGrayscale", MP_OBJ_FROM_PTR(&grayscale_mode_noop_obj));
}
