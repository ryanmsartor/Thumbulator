// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include "poly_protocol.h"
#include "poly_gpio.h"
#include "guest_registers.h"
#include "pin_compat.h"
#include "tetracheilostoma_polysynth_source.h"
#include "py/compile.h"
#include "py/runtime.h"
#include <time.h>

static const tetracheilostoma_config *active_config;
static tetracheilostoma_poly_gpio gpio_model;

static bool poly_gpio_read(unsigned pin)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return false;
    return tetracheilostoma_poly_gpio_sample(&gpio_model, pin,
               (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec);
}
static mp_obj_t poly_bind(mp_obj_t channel, mp_obj_t pin)
{
    mp_int_t c = mp_obj_get_int(channel);
    uint32_t number;
    if (c < 0 || c >= TETRACHEILOSTOMA_POLY_CHANNELS ||
        !tetracheilostoma_machine_pin_id(pin, &number) ||
        !tetracheilostoma_poly_gpio_bind(&gpio_model, (unsigned)c, number))
        mp_raise_ValueError(MP_ERROR_TEXT("invalid polysynth output pin"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(poly_bind_obj, poly_bind);

static mp_obj_t poly_emit(size_t n_args, const mp_obj_t *args)
{
    (void)n_args;
    mp_int_t op = mp_obj_get_int(args[0]), channel = mp_obj_get_int(args[1]);
    mp_int_t value = mp_obj_get_int(args[2]), hz = mp_obj_get_int(args[3]);
    struct timespec now;
    if (op < TETRACHEILOSTOMA_POLY_RESET || op > TETRACHEILOSTOMA_POLY_MIXER ||
        channel < 0 || channel >= TETRACHEILOSTOMA_POLY_CHANNELS || value < 0 ||
        (uint64_t)value > UINT32_MAX || hz < 0 || (uint64_t)hz > UINT32_MAX)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid polysynth command"));
    if (!active_config || !active_config->poly_event)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("polysynth audio unavailable"));
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("polysynth clock unavailable"));
    tetracheilostoma_poly_event event = {
        (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec,
        (uint32_t)op, (uint32_t)channel, (uint32_t)value, (uint32_t)hz
    };
    tetracheilostoma_poly_gpio_event(&gpio_model, &event);
    if (!active_config->poly_event(active_config->context, &event))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("polysynth output failed"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(poly_emit_obj, 4, 4, poly_emit);

void tetracheilostoma_polysynth_register(const tetracheilostoma_config *config)
{
    mp_obj_t native = mp_obj_new_module(qstr_from_str("_tetra_poly"));
    mp_obj_dict_store(MP_OBJ_FROM_PTR(mp_obj_module_get_globals(native)),
                      MP_OBJ_NEW_QSTR(qstr_from_str("emit")), MP_OBJ_FROM_PTR(&poly_emit_obj));
    mp_obj_dict_store(MP_OBJ_FROM_PTR(mp_obj_module_get_globals(native)),
                      MP_OBJ_NEW_QSTR(qstr_from_str("bind")), MP_OBJ_FROM_PTR(&poly_bind_obj));
    tetracheilostoma_poly_gpio_init(&gpio_model);
    tetracheilostoma_guest_set_gpio_reader(poly_gpio_read);
    qstr name = qstr_from_str("rp2");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get(), *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    active_config = config;
    mp_globals_set(globals); mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, tetracheilostoma_polysynth_source,
                                                   sizeof(tetracheilostoma_polysynth_source) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals); mp_locals_set(previous_locals);
}

void tetracheilostoma_polysynth_detach(void)
{
    tetracheilostoma_guest_set_gpio_reader(NULL);
    active_config = NULL;
}
