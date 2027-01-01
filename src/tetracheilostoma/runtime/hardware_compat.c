// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hardware_compat.h"
#include "module.h"

void tetracheilostoma_hardware_compat_register(void)
{
    static const char *const button_names[] = { "buttonL", "buttonR", "buttonU", "buttonD", "buttonA", "buttonB" };
    static const char *const pin_names[] = { "swL", "swR", "swU", "swD", "swA", "swB" };
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t hardware = mp_obj_new_module(qstr_from_str("thumbyHardware"));
    mp_obj_t machine = mp_obj_new_module(qstr_from_str("machine"));
    mp_obj_t pin_type = mp_load_attr(machine, qstr_from_str("Pin"));
    mp_obj_t pwm_type = mp_load_attr(machine, qstr_from_str("PWM"));
    mp_obj_t buzzer_pin = mp_call_function_1(pin_type, MP_OBJ_NEW_SMALL_INT(28));
    mp_obj_t id_args[] = {
        MP_OBJ_NEW_SMALL_INT(12),
        mp_load_attr(pin_type, qstr_from_str("IN")),
        mp_load_attr(pin_type, qstr_from_str("PULL_UP"))
    };
    for (size_t i = 0; i < sizeof(button_names) / sizeof(button_names[0]); ++i) {
        mp_obj_t button = mp_load_attr(thumby, qstr_from_str(button_names[i]));
        tetracheilostoma_add_attribute(hardware, pin_names[i], mp_load_attr(button, qstr_from_str("pin")));
    }
    mp_obj_t reset = mp_load_attr(machine, qstr_from_str("reset"));
    tetracheilostoma_add_attribute(hardware, "reset", reset);
    tetracheilostoma_add_attribute(thumby, "reset", reset);
    tetracheilostoma_add_attribute(hardware, "swBuzzer", mp_call_function_1(pwm_type, buzzer_pin));
    tetracheilostoma_add_attribute(hardware, "IDPin",
                                   mp_call_function_n_kw(pin_type, 3, 0, id_args));
    tetracheilostoma_add_attribute(hardware, "HWID", MP_OBJ_NEW_SMALL_INT(0));
    tetracheilostoma_add_attribute(hardware, "i2c", mp_const_none);
    tetracheilostoma_add_attribute(hardware, "spi", mp_const_none);
    tetracheilostoma_add_attribute(hardware, "__version__", mp_obj_new_str("2.0", 3));
    tetracheilostoma_add_attribute(thumby, "thumbyHardware", hardware);
}
