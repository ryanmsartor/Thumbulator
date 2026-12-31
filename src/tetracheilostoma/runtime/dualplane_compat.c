// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "py/compile.h"
#include "py/runtime.h"

/* Adapt the recognized dual-plane display interface to the host display.
 * The exported raw view covers both planes, as pointer users of the original
 * library access the underlying contiguous allocation beyond the first view. */
static const char source[] =
    "import thumby\n"
    "class Display:\n"
    "    def __init__(self):\n"
    "        self.drawBuffer = bytearray(720)\n"
    "        self.buffer = memoryview(self.drawBuffer)[:360]\n"
    "        self.shading = memoryview(self.drawBuffer)[360:]\n"
    "        thumby.display.setFPS(60)\n"
    "    def update(self):\n"
    "        thumby.display.display.buffer[:] = self.buffer\n"
    "        thumby.display.display.shading[:] = self.shading\n"
    "        thumby.display.update()\n"
    "display = Display()\n"
    "display_buffer = display.drawBuffer\n"
    "display_update = display.update\n";

void tetracheilostoma_dualplane_register(void)
{
    qstr name = qstr_from_str("display");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get(), *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_globals_set(globals); mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, source, sizeof(source) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals); mp_locals_set(previous_locals);
}
