// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine_compat.h"
#include "module.h"

#include "py/compile.h"
#include "py/runtime.h"

static const char machine_compat_source[] =
    "class Pin:\n"
    "    IN = 0\n"
    "    OUT = 1\n"
    "    OPEN_DRAIN = 2\n"
    "    PULL_UP = 1\n"
    "    PULL_DOWN = 2\n"
    "    PULL_NONE = 0\n"
    "    def __init__(self, pin, mode=None, pull=None, value=None):\n"
    "        self.id = pin\n"
    "        self.mode = mode\n"
    "        self.pull = pull\n"
    "        self._value = 0 if value is None else int(bool(value))\n"
    "    def init(self, mode=None, pull=None, value=None):\n"
    "        if mode is not None: self.mode = mode\n"
    "        if pull is not None: self.pull = pull\n"
    "        if value is not None: self._value = int(bool(value))\n"
    "    def value(self, *args):\n"
    "        if args: self._value = int(bool(args[0]))\n"
    "        return self._value\n"
    "    __call__ = value\n"
    "    def on(self): self._value = 1\n"
    "    def off(self): self._value = 0\n"
    "    def toggle(self): self._value = 1 - self._value\n"
    "\n"
    "class SPI:\n"
    "    MSB = 0\n"
    "    LSB = 1\n"
    "    def __init__(self, id=0, **kwargs):\n"
    "        self.id = id\n"
    "        self.init(**kwargs)\n"
    "    def init(self, baudrate=100000, polarity=0, phase=0, bits=8, firstbit=0, **kwargs):\n"
    "        self.baudrate = baudrate\n"
    "        self.polarity = polarity\n"
    "        self.phase = phase\n"
    "        self.bits = bits\n"
    "        self.firstbit = firstbit\n"
    "    def deinit(self): pass\n"
    "    def write(self, data): pass\n"
    "    def read(self, count, write=0): return bytes([write & 255]) * count\n"
    "    def readinto(self, buffer, write=0):\n"
    "        for i in range(len(buffer)): buffer[i] = write & 255\n"
    "    def write_readinto(self, write_buffer, read_buffer):\n"
    "        for i in range(min(len(write_buffer), len(read_buffer))): read_buffer[i] = 0\n"
    "\n";

void thumbulator_native_machine_compat_register(void)
{
    qstr name = qstr_from_str("_tetracheilostoma_machine_compat");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get();
    mp_obj_dict_t *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, machine_compat_source,
                                                  sizeof(machine_compat_source) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_globals_set(globals);
    mp_locals_set(globals);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals);
    mp_locals_set(previous_locals);

    mp_obj_t machine = mp_import_name(qstr_from_str("machine"), mp_const_true,
                                      MP_OBJ_NEW_SMALL_INT(0));
    thumbulator_native_add_attribute(machine, "Pin", mp_load_attr(module, qstr_from_str("Pin")));
    thumbulator_native_add_attribute(machine, "SPI", mp_load_attr(module, qstr_from_str("SPI")));
}
