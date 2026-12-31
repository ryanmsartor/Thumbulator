// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "py/compile.h"
#include "py/runtime.h"

static const char ssd1306grey_display_adapter[] =
    "import thumby\n"
    "class SSD1306_SPI_Grey:\n"
    "    def __init__(self, delay_start):\n"
    "        self.width = 72\n"
    "        self.height = 40\n"
    "        self.buffer_size = 360\n"
    "        self.buffer1 = bytearray(360)\n"
    "        self.buffer2 = bytearray(360)\n"
    "        self._display = thumby.display.display\n"
    "    def fill(self, shade):\n"
    "        a = 255 if shade & 1 else 0\n"
    "        b = 255 if shade & 2 else 0\n"
    "        for i in range(360):\n"
    "            self.buffer1[i] = a\n"
    "            self.buffer2[i] = b\n"
    "    def pixel(self, x, y, shade):\n"
    "        if x < 0 or x >= 72 or y < 0 or y >= 40: return\n"
    "        offset = (y >> 3) * 72 + x\n"
    "        mask = 1 << (y & 7)\n"
    "        if shade & 1: self.buffer1[offset] |= mask\n"
    "        else: self.buffer1[offset] &= 255 ^ mask\n"
    "        if shade & 2: self.buffer2[offset] |= mask\n"
    "        else: self.buffer2[offset] &= 255 ^ mask\n"
    "    def show(self):\n"
    "        for i in range(360):\n"
    "            self._display.buffer[i] = self.buffer2[i]\n"
    "            self._display.shading[i] = self.buffer1[i] ^ self.buffer2[i]\n"
    "        self._display.show()\n"
    "    def start(self): pass\n"
    "    def teardown(self): pass\n"
    "    def contrast(self, value):\n"
    "        thumby.display.brightness(max(0, min(127, value >> 1)))\n";

void tetracheilostoma_ssd1306grey_compat_register(void)
{
    qstr name = qstr_from_str("ssd1306grey");
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_dict_t *previous_globals = mp_globals_get();
    mp_obj_dict_t *previous_locals = mp_locals_get();
    mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
    mp_globals_set(globals);
    mp_locals_set(globals);
    mp_lexer_t *lexer = mp_lexer_new_from_str_len(name, ssd1306grey_display_adapter,
                                                   sizeof(ssd1306grey_display_adapter) - 1, false);
    mp_parse_tree_t tree = mp_parse(lexer, MP_PARSE_FILE_INPUT);
    mp_call_function_0(mp_compile(&tree, name, false));
    mp_globals_set(previous_globals);
    mp_locals_set(previous_locals);
}
