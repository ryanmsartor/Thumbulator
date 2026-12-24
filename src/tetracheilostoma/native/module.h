// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_MODULE_H
#define THUMBULATOR_NATIVE_MODULE_H

#include "py/runtime.h"
#include <limits.h>

static inline int thumbulator_native_int(mp_obj_t value)
{
    mp_int_t number = mp_obj_get_int(value);
    if (number < INT_MIN || number > INT_MAX)
        mp_raise_msg(&mp_type_OverflowError, MP_ERROR_TEXT("coordinate outside supported range"));
    return (int)number;
}

static inline void thumbulator_native_add_attribute(mp_obj_t module, const char *name, mp_obj_t value)
{
    mp_obj_dict_store(MP_OBJ_FROM_PTR(mp_obj_module_get_globals(module)),
                      MP_OBJ_NEW_QSTR(qstr_from_str(name)), value);
}

#endif
