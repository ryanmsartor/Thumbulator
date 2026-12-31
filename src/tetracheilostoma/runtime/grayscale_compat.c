// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "grayscale_compat.h"
#include "module.h"
#include "framebuffer.h"

static mp_obj_t grayscale_sprite_factory(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("width"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = MP_OBJ_NULL } },
        { qstr_from_str("height"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = MP_OBJ_NULL } },
        { qstr_from_str("bitmapData"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = MP_OBJ_NULL } },
        { qstr_from_str("x"), MP_ARG_OBJ, { .u_obj = MP_OBJ_NEW_SMALL_INT(0) } },
        { qstr_from_str("y"), MP_ARG_OBJ, { .u_obj = MP_OBJ_NEW_SMALL_INT(0) } },
        { qstr_from_str("key"), MP_ARG_OBJ, { .u_obj = MP_OBJ_NEW_SMALL_INT(-1) } },
        { qstr_from_str("mirrorX"), MP_ARG_OBJ, { .u_obj = mp_const_false } },
        { qstr_from_str("mirrorY"), MP_ARG_OBJ, { .u_obj = mp_const_false } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_obj_t call_args[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all(n_args, args, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    for (size_t i = 0; i < MP_ARRAY_SIZE(allowed); ++i) call_args[i] = values[i].u_obj;
    mp_obj_t bitmap = call_args[2];
    bool two_planes = mp_obj_is_type(bitmap, &mp_type_tuple) || mp_obj_is_type(bitmap, &mp_type_list);
    if (two_planes) {
        mp_obj_t *planes;
        mp_obj_get_array_fixed_n(bitmap, 2, &planes);
        call_args[2] = planes[0];
    }
    mp_obj_t sprite_type = mp_load_attr(mp_import_name(qstr_from_str("thumby"), mp_const_none,
                                                       MP_OBJ_NEW_SMALL_INT(0)),
                                        qstr_from_str("Sprite"));
    mp_obj_t sprite = mp_call_function_n_kw(sprite_type, MP_ARRAY_SIZE(call_args), 0, call_args);
    if (two_planes) mp_store_attr(sprite, qstr_from_str("bitmap"), bitmap);
    return sprite;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(grayscale_sprite_factory_obj, 0, grayscale_sprite_factory);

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
