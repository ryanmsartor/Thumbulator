// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "module.h"
#include "tetracheilostoma_saves_source.h"
#include "py/compile.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The pinned VfsPosix reuses one buffer for both rename paths. */
static const char *save_filesystem_root;

static mp_obj_t saves_rename(mp_obj_t from, mp_obj_t to)
{
    const char *old_name = mp_obj_str_get_str(from), *new_name = mp_obj_str_get_str(to);
    size_t root_len = strlen(save_filesystem_root);
    size_t old_len = strlen(old_name), new_len = strlen(new_name);
    char *paths = malloc(root_len * 2 + old_len + new_len + 2);
    int result, error;
    if (paths == NULL) mp_raise_OSError(ENOMEM);
    memcpy(paths, save_filesystem_root, root_len);
    memcpy(paths + root_len, old_name, old_len + 1);
    char *target = paths + root_len + old_len + 1;
    memcpy(target, save_filesystem_root, root_len);
    memcpy(target + root_len, new_name, new_len + 1);
    result = rename(paths, target);
    error = errno;
    free(paths);
    if (result != 0) mp_raise_OSError(error);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(saves_rename_obj, saves_rename);

void tetracheilostoma_saves_register(const char *filesystem_root, bool storage_available)
{
    qstr name = qstr_from_str("thumbySaves");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get();
    mp_obj_dict_t *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    save_filesystem_root = filesystem_root != NULL ? filesystem_root : "";
    tetracheilostoma_add_attribute(module, "_rename", MP_OBJ_FROM_PTR(&saves_rename_obj));
    tetracheilostoma_add_attribute(module, "_storage_available", mp_obj_new_bool(storage_available));
    mp_globals_set(globals);
    mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, tetracheilostoma_saves_source,
                                                   sizeof(tetracheilostoma_saves_source) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals);
    mp_locals_set(previous_locals);
    tetracheilostoma_add_attribute(mp_obj_new_module(qstr_from_str("thumby")), "saveData",
                                     mp_load_attr(module, qstr_from_str("saveData")));
}
