// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tetracheilostoma_ssd1306_source.h"
#include "py/compile.h"
#include "py/runtime.h"

void tetracheilostoma_ssd1306_compat_register(void)
{
    qstr name = qstr_from_str("ssd1306");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get();
    mp_obj_dict_t *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_globals_set(globals);
    mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, tetracheilostoma_ssd1306_source,
                                                   sizeof(tetracheilostoma_ssd1306_source) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals);
    mp_locals_set(previous_locals);
}
