// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "buttons.h"
#include "module.h"

static const tetracheilostoma_config *active_config;
static uint32_t previous_buttons;
static uint32_t latched_buttons;
static qstr attr_pressed, attr_just_pressed, attr_update, attr_pin;

static uint32_t read_buttons(void)
{
    uint32_t buttons = UINT32_MAX;
    if (active_config->buttons == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("button input unavailable"));
    if (!active_config->buttons(active_config->context, &buttons) ||
        (buttons & ~THUMBULATOR_BUTTON_ALL) != 0)
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("button input failed"));
    return buttons;
}

bool tetracheilostoma_buttons_pin_level(unsigned pin, bool *level)
{
    uint32_t mask;
    switch (pin) {
    case 3: mask = THUMBULATOR_BUTTON_LEFT; break;
    case 5: mask = THUMBULATOR_BUTTON_RIGHT; break;
    case 4: mask = THUMBULATOR_BUTTON_UP; break;
    case 6: mask = THUMBULATOR_BUTTON_DOWN; break;
    case 27: mask = THUMBULATOR_BUTTON_A; break;
    case 24: mask = THUMBULATOR_BUTTON_B; break;
    default: return false;
    }
    if (level == NULL || active_config == NULL || active_config->buttons == NULL) return false;
    *level = (read_buttons() & mask) == 0;
    return true;
}

static mp_obj_t pressed(uint32_t mask)
{
    return mp_obj_new_bool((read_buttons() & mask) != 0);
}

static bool just_pressed(uint32_t mask)
{
    bool current = (read_buttons() & mask) != 0;
    bool result = (current && (previous_buttons & mask) == 0) || (latched_buttons & mask) != 0;
    latched_buttons &= ~mask;
    if (current) previous_buttons |= mask;
    else previous_buttons &= ~mask;
    return result;
}

static mp_obj_t update_button(uint32_t mask)
{
    bool current = (read_buttons() & mask) != 0;
    if (current && (previous_buttons & mask) == 0) latched_buttons |= mask;
    if (current) previous_buttons |= mask;
    else previous_buttons &= ~mask;
    return mp_const_none;
}

#define BUTTON_FUNCTION(name, mask) \
    static mp_obj_t name(void) { return pressed(mask); } \
    static MP_DEFINE_CONST_FUN_OBJ_0(name##_obj, name)

#define BUTTON_METHODS(name, mask) \
    BUTTON_FUNCTION(name, mask); \
    static mp_obj_t name##_just(void) { return mp_obj_new_bool(just_pressed(mask)); } \
    static MP_DEFINE_CONST_FUN_OBJ_0(name##_just_obj, name##_just); \
    static mp_obj_t name##_update(void) { return update_button(mask); } \
    static MP_DEFINE_CONST_FUN_OBJ_0(name##_update_obj, name##_update)

BUTTON_METHODS(button_a, THUMBULATOR_BUTTON_A);
BUTTON_METHODS(button_b, THUMBULATOR_BUTTON_B);
BUTTON_METHODS(button_u, THUMBULATOR_BUTTON_UP);
BUTTON_METHODS(button_d, THUMBULATOR_BUTTON_DOWN);
BUTTON_METHODS(button_l, THUMBULATOR_BUTTON_LEFT);
BUTTON_METHODS(button_r, THUMBULATOR_BUTTON_RIGHT);
BUTTON_FUNCTION(input_pressed, THUMBULATOR_BUTTON_ALL);
BUTTON_FUNCTION(action_pressed, THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_B);
BUTTON_FUNCTION(dpad_pressed, THUMBULATOR_BUTTON_UP | THUMBULATOR_BUTTON_DOWN |
                              THUMBULATOR_BUTTON_LEFT | THUMBULATOR_BUTTON_RIGHT);

void tetracheilostoma_buttons_update_all(void)
{
    update_button(THUMBULATOR_BUTTON_A);
    update_button(THUMBULATOR_BUTTON_B);
    update_button(THUMBULATOR_BUTTON_UP);
    update_button(THUMBULATOR_BUTTON_DOWN);
    update_button(THUMBULATOR_BUTTON_LEFT);
    update_button(THUMBULATOR_BUTTON_RIGHT);
}

static mp_obj_t input_just_pressed(void)
{
    return mp_obj_new_bool(just_pressed(THUMBULATOR_BUTTON_A) ||
                           just_pressed(THUMBULATOR_BUTTON_B) ||
                           just_pressed(THUMBULATOR_BUTTON_UP) ||
                           just_pressed(THUMBULATOR_BUTTON_DOWN) ||
                           just_pressed(THUMBULATOR_BUTTON_LEFT) ||
                           just_pressed(THUMBULATOR_BUTTON_RIGHT));
}
static MP_DEFINE_CONST_FUN_OBJ_0(input_just_pressed_obj, input_just_pressed);

static mp_obj_t action_just_pressed(void)
{
    return mp_obj_new_bool(just_pressed(THUMBULATOR_BUTTON_A) || just_pressed(THUMBULATOR_BUTTON_B));
}
static MP_DEFINE_CONST_FUN_OBJ_0(action_just_pressed_obj, action_just_pressed);

static mp_obj_t dpad_just_pressed(void)
{
    return mp_obj_new_bool(just_pressed(THUMBULATOR_BUTTON_UP) ||
                           just_pressed(THUMBULATOR_BUTTON_DOWN) ||
                           just_pressed(THUMBULATOR_BUTTON_LEFT) ||
                           just_pressed(THUMBULATOR_BUTTON_RIGHT));
}
static MP_DEFINE_CONST_FUN_OBJ_0(dpad_just_pressed_obj, dpad_just_pressed);

typedef struct {
    mp_obj_base_t base;
    uint32_t mask;
} tetracheilostoma_button_pin;

static mp_obj_t button_pin_value(mp_obj_t self)
{
    tetracheilostoma_button_pin *pin = MP_OBJ_TO_PTR(self);
    return MP_OBJ_NEW_SMALL_INT((read_buttons() & pin->mask) == 0 ? 1 : 0);
}
static MP_DEFINE_CONST_FUN_OBJ_1(button_pin_value_obj, button_pin_value);

static void button_pin_attr(mp_obj_t self, qstr attr, mp_obj_t *dest)
{
    if (dest[0] == MP_OBJ_NULL && attr == qstr_from_str("value")) {
        dest[0] = MP_OBJ_FROM_PTR(&button_pin_value_obj);
        dest[1] = self;
    }
}

static mp_obj_type_t button_pin_type = { { &mp_type_type }, .attr = button_pin_attr };

typedef struct {
    mp_obj_base_t base;
    uint32_t mask;
    mp_obj_t pressed_fn, just_fn, update_fn, pin;
} tetracheilostoma_button;

static mp_obj_t button_unary_op(mp_unary_op_t op, mp_obj_t self)
{
    tetracheilostoma_button *button = MP_OBJ_TO_PTR(self);
    if (op == MP_UNARY_OP_HASH) return MP_OBJ_NEW_SMALL_INT(button->mask);
    return MP_OBJ_NULL;
}

static void button_attr(mp_obj_t self, qstr attr, mp_obj_t *dest)
{
    tetracheilostoma_button *button = MP_OBJ_TO_PTR(self);
    if (dest[0] != MP_OBJ_NULL) return;
    if (attr == attr_pressed) dest[0] = button->pressed_fn;
    else if (attr == attr_just_pressed) dest[0] = button->just_fn;
    else if (attr == attr_update) dest[0] = button->update_fn;
    else if (attr == attr_pin) dest[0] = button->pin;
}

static mp_obj_type_t button_type = {
    { &mp_type_type }, .unary_op = button_unary_op, .attr = button_attr
};

static void add_button(mp_obj_t thumby, const char *name, uint32_t mask,
                       mp_obj_t pressed_fn, mp_obj_t just_fn, mp_obj_t update_fn)
{
    tetracheilostoma_button *button = mp_obj_malloc(tetracheilostoma_button, &button_type);
    tetracheilostoma_button_pin *pin = mp_obj_malloc(tetracheilostoma_button_pin, &button_pin_type);
    pin->mask = mask;
    button->mask = mask;
    button->pin = MP_OBJ_FROM_PTR(pin);
    button->pressed_fn = pressed_fn;
    button->just_fn = just_fn;
    button->update_fn = update_fn;
    tetracheilostoma_add_attribute(thumby, name, MP_OBJ_FROM_PTR(button));
}

#define ADD_BUTTON(thumby, name, mask, function) \
    add_button(thumby, name, mask, MP_OBJ_FROM_PTR(&function##_obj), \
               MP_OBJ_FROM_PTR(&function##_just_obj), MP_OBJ_FROM_PTR(&function##_update_obj))

void tetracheilostoma_buttons_register(const tetracheilostoma_config *config)
{
    static const char *const names[] = { "buttonA", "buttonB", "buttonU", "buttonD", "buttonL", "buttonR",
                                         "inputPressed", "actionPressed", "dpadPressed",
                                         "inputJustPressed", "actionJustPressed", "dpadJustPressed" };
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t buttons = mp_obj_new_module(qstr_from_str("thumbyButton"));
    size_t i;
    button_type.name = qstr_from_str("ButtonClass");
    button_pin_type.name = qstr_from_str("ButtonPin");
    active_config = config;
    previous_buttons = 0;
    latched_buttons = 0;
    attr_pressed = qstr_from_str("pressed");
    attr_just_pressed = qstr_from_str("justPressed");
    attr_update = qstr_from_str("update");
    attr_pin = qstr_from_str("pin");
    ADD_BUTTON(thumby, "buttonA", THUMBULATOR_BUTTON_A, button_a);
    ADD_BUTTON(thumby, "buttonB", THUMBULATOR_BUTTON_B, button_b);
    ADD_BUTTON(thumby, "buttonU", THUMBULATOR_BUTTON_UP, button_u);
    ADD_BUTTON(thumby, "buttonD", THUMBULATOR_BUTTON_DOWN, button_d);
    ADD_BUTTON(thumby, "buttonL", THUMBULATOR_BUTTON_LEFT, button_l);
    ADD_BUTTON(thumby, "buttonR", THUMBULATOR_BUTTON_RIGHT, button_r);
    tetracheilostoma_add_attribute(thumby, "inputPressed", MP_OBJ_FROM_PTR(&input_pressed_obj));
    tetracheilostoma_add_attribute(thumby, "actionPressed", MP_OBJ_FROM_PTR(&action_pressed_obj));
    tetracheilostoma_add_attribute(thumby, "dpadPressed", MP_OBJ_FROM_PTR(&dpad_pressed_obj));
    tetracheilostoma_add_attribute(thumby, "inputJustPressed", MP_OBJ_FROM_PTR(&input_just_pressed_obj));
    tetracheilostoma_add_attribute(thumby, "actionJustPressed", MP_OBJ_FROM_PTR(&action_just_pressed_obj));
    tetracheilostoma_add_attribute(thumby, "dpadJustPressed", MP_OBJ_FROM_PTR(&dpad_just_pressed_obj));
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        tetracheilostoma_add_attribute(buttons, names[i], mp_load_attr(thumby, qstr_from_str(names[i])));
}

void tetracheilostoma_buttons_detach(void)
{
    active_config = NULL;
}
