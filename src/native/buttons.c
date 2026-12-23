// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "buttons.h"
#include "module.h"

static const thumbulator_native_config *active_config;

static mp_obj_t pressed(uint32_t mask)
{
    uint32_t buttons;
    if (active_config->buttons == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("button input unavailable"));
    if (!active_config->buttons(active_config->context, &buttons) ||
        (buttons & ~THUMBULATOR_BUTTON_ALL) != 0)
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("button input failed"));
    return mp_obj_new_bool((buttons & mask) != 0);
}

#define BUTTON_FUNCTION(name, mask) \
    static mp_obj_t name(void) { return pressed(mask); } \
    static MP_DEFINE_CONST_FUN_OBJ_0(name##_obj, name)

BUTTON_FUNCTION(button_a, THUMBULATOR_BUTTON_A);
BUTTON_FUNCTION(button_b, THUMBULATOR_BUTTON_B);
BUTTON_FUNCTION(button_u, THUMBULATOR_BUTTON_UP);
BUTTON_FUNCTION(button_d, THUMBULATOR_BUTTON_DOWN);
BUTTON_FUNCTION(button_l, THUMBULATOR_BUTTON_LEFT);
BUTTON_FUNCTION(button_r, THUMBULATOR_BUTTON_RIGHT);
BUTTON_FUNCTION(input_pressed, THUMBULATOR_BUTTON_ALL);
BUTTON_FUNCTION(action_pressed, THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_B);
BUTTON_FUNCTION(dpad_pressed, THUMBULATOR_BUTTON_UP | THUMBULATOR_BUTTON_DOWN |
                              THUMBULATOR_BUTTON_LEFT | THUMBULATOR_BUTTON_RIGHT);

static void add_button(mp_obj_t thumby, const char *name, const char *module_name, mp_obj_t function)
{
    mp_obj_t button = mp_obj_new_module(qstr_from_str(module_name));
    thumbulator_native_add_attribute(button, "pressed", function);
    thumbulator_native_add_attribute(thumby, name, button);
}

void thumbulator_native_buttons_register(const thumbulator_native_config *config)
{
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    active_config = config;
    add_button(thumby, "buttonA", "_thumbulator_button_a", MP_OBJ_FROM_PTR(&button_a_obj));
    add_button(thumby, "buttonB", "_thumbulator_button_b", MP_OBJ_FROM_PTR(&button_b_obj));
    add_button(thumby, "buttonU", "_thumbulator_button_u", MP_OBJ_FROM_PTR(&button_u_obj));
    add_button(thumby, "buttonD", "_thumbulator_button_d", MP_OBJ_FROM_PTR(&button_d_obj));
    add_button(thumby, "buttonL", "_thumbulator_button_l", MP_OBJ_FROM_PTR(&button_l_obj));
    add_button(thumby, "buttonR", "_thumbulator_button_r", MP_OBJ_FROM_PTR(&button_r_obj));
    thumbulator_native_add_attribute(thumby, "inputPressed", MP_OBJ_FROM_PTR(&input_pressed_obj));
    thumbulator_native_add_attribute(thumby, "actionPressed", MP_OBJ_FROM_PTR(&action_pressed_obj));
    thumbulator_native_add_attribute(thumby, "dpadPressed", MP_OBJ_FROM_PTR(&dpad_pressed_obj));
}

void thumbulator_native_buttons_detach(void)
{
    active_config = NULL;
}
