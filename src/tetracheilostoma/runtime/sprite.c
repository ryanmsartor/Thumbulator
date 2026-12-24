// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sprite.h"
#include "module.h"
#include "tetracheilostoma_sprite_source.h"

#include "py/compile.h"

void tetracheilostoma_sprite_register(void)
{
    qstr name = qstr_from_str("thumbySprite");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get();
    mp_obj_dict_t *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_lexer_t *lexer;
    mp_parse_tree_t tree;
    mp_globals_set(globals);
    mp_locals_set(globals);
    lexer = mp_lexer_new_from_str_len(name, tetracheilostoma_sprite_source,
                                     sizeof(tetracheilostoma_sprite_source) - 1, false);
    tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals);
    mp_locals_set(previous_locals);
    tetracheilostoma_add_attribute(mp_obj_new_module(qstr_from_str("thumby")), "Sprite",
                                     mp_load_attr(module, qstr_from_str("Sprite")));
}
