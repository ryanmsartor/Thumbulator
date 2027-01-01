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
    for (size_t i = 0; i < sizeof(button_names) / sizeof(button_names[0]); ++i) {
        mp_obj_t button = mp_load_attr(thumby, qstr_from_str(button_names[i]));
        tetracheilostoma_add_attribute(hardware, pin_names[i], mp_load_attr(button, qstr_from_str("pin")));
    }
    mp_obj_t reset = mp_load_attr(machine, qstr_from_str("reset"));
    tetracheilostoma_add_attribute(hardware, "reset", reset);
    tetracheilostoma_add_attribute(thumby, "reset", reset);
    tetracheilostoma_add_attribute(hardware, "__version__", mp_obj_new_str("2.0", 3));
}
