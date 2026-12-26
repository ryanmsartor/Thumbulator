// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "module.h"
#include "py/compile.h"

/* Keep the owner alive and check each access against the current buffer.
 * Viper's word pointers index little-endian elements, not byte offsets. */
static const char adapters[] =
    "class BufferPointer:\n"
    "    def __init__(self, data, width):\n"
    "        if not isinstance(data, (bytes, bytearray, memoryview)):\n"
    "            raise TypeError('expected a byte buffer')\n"
    "        self.data = data\n"
    "        self.width = width\n"
    "    def offset(self, index):\n"
    "        if index < 0 or index >= len(self.data) // self.width:\n"
    "            raise IndexError('pointer index out of range')\n"
    "        return index * self.width\n"
    "    def __getitem__(self, index):\n"
    "        pos = self.offset(index)\n"
    "        result = self.data[pos]\n"
    "        for i in range(1, self.width):\n"
    "            result |= self.data[pos+i] << (8*i)\n"
    "        return result\n"
    "    def __setitem__(self, index, value):\n"
    "        pos = self.offset(index)\n"
    "        for i in range(self.width):\n"
    "            self.data[pos+i] = (value >> (8*i)) & 255\n"
    "def ptr8(data): return BufferPointer(data, 1)\n"
    "def ptr16(data): return BufferPointer(data, 2)\n"
    "def ptr32(data): return BufferPointer(data, 4)\n";

static mp_obj_t unavailable_thread(mp_obj_t function, mp_obj_t args)
{
    (void)function;
    (void)args;
    mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("worker threads unavailable"));
}
static MP_DEFINE_CONST_FUN_OBJ_2(unavailable_thread_obj, unavailable_thread);

void tetracheilostoma_viper_register(void)
{
    qstr name = qstr_from_str("_tetra_buffers");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_obj_dict_t *previous = mp_globals_get();
    mp_globals_set(globals);
    mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, adapters, sizeof(adapters) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous);
    mp_locals_set(previous);
    mp_obj_t builtins = mp_obj_new_dict(3);
    MP_STATE_VM(mp_module_builtins_override_dict) = MP_OBJ_TO_PTR(builtins);
    const char *names[] = {"ptr8", "ptr16", "ptr32"};
    for (unsigned i = 0; i < 3; ++i) {
        mp_obj_t key = MP_OBJ_NEW_QSTR(qstr_from_str(names[i]));
        mp_obj_dict_store(builtins, key, mp_obj_dict_get(MP_OBJ_FROM_PTR(globals), key));
    }
    mp_obj_t thread = mp_obj_new_module(qstr_from_str("_thread"));
    tetracheilostoma_add_attribute(thread, "start_new_thread", MP_OBJ_FROM_PTR(&unavailable_thread_obj));
    mp_obj_new_module(qstr_from_str("emulator"));
}
