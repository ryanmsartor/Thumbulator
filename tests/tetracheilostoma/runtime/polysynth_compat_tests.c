// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

typedef struct { tetracheilostoma_poly_event events[16]; size_t count; } recorder;
static bool record(void *context, const tetracheilostoma_poly_event *event)
{
    recorder *r = context;
    if (r->count == sizeof(r->events) / sizeof(r->events[0])) return false;
    r->events[r->count++] = *event;
    return true;
}

int main(void)
{
    static const char script[] =
        "import rp2, machine\n"
        "scope = {'__name__': 'polysynth', 'rp2': rp2}\n"
        "exec('@rp2.asm_pio(out_init=rp2.PIO.OUT_LOW)\\ndef pio_mixer(): pass\\n'\n"
        "     '@rp2.asm_pio(out_init=rp2.PIO.OUT_LOW)\\ndef pio_wavegen(): pass\\n'\n"
        "     '@rp2.asm_pio(out_init=rp2.PIO.OUT_LOW)\\ndef pio_lfsr(): pass\\n', scope)\n"
        "def unknown(): pass\n"
        "try:\n"
        "    rp2.asm_pio()(unknown)\n"
        "    raise AssertionError\n"
        "except NotImplementedError: pass\n"
        "def pio_wavegen(): pass\n"
        "try:\n"
        "    rp2.asm_pio()(pio_wavegen)\n"
        "    raise AssertionError\n"
        "except NotImplementedError: pass\n"
        "try:\n"
        "    rp2.StateMachine(0, 'pio_mixer')\n"
        "    raise AssertionError\n"
        "except NotImplementedError: pass\n"
        "m = rp2.StateMachine(0, scope['pio_mixer'])\n"
        "a = rp2.StateMachine(3, scope['pio_wavegen'], out_base=machine.Pin(7))\n"
        "b = rp2.StateMachine(7, scope['pio_lfsr'], out_base=machine.Pin(8))\n"
        "gpio = ptr32(0x40014000)\n"
        "assert gpio[14] in (0, 512) and machine.mem32[0x40014038] in (0, 512)\n"
        "assert gpio[16] in (0, 512)\n"
        "try: gpio[15]\n"
        "except IndexError: pass\n"
        "else: raise AssertionError\n"
        "try: gpio[14] = 1\n"
        "except IndexError: pass\n"
        "else: raise AssertionError\n"
        "a.active(1)\n"
        "assert a.active() == 1 and a.tx_fifo() == 0\n"
        "a.put(9)\n"
        "b.put(19)\n"
        "m.put(2)\n"
        "a.active(0)\n"
        "try:\n"
        "    b.put(1, 1)\n"
        "    raise AssertionError\n"
        "except NotImplementedError: pass\n";
    thumby_framebuffer framebuffer = { 0 };
    recorder events = { 0 };
    tetracheilostoma_config config = { .framebuffer = &framebuffer, .context = &events,
                                      .polysynth_compat = true, .poly_event = record,
                                      .hide_emulator_module = true };
    CHECK(tetracheilostoma_run(&config, script) == TETRACHEILOSTOMA_OK);
    CHECK(events.count == 7);
    CHECK(events.events[0].operation == TETRACHEILOSTOMA_POLY_RESET);
    CHECK(events.events[1].operation == TETRACHEILOSTOMA_POLY_CONFIGURE && events.events[1].channel == 0 && events.events[1].value == 0 && events.events[1].tick_hz == 15625000);
    CHECK(events.events[2].operation == TETRACHEILOSTOMA_POLY_CONFIGURE && events.events[2].channel == 1 && events.events[2].value == 1);
    CHECK(events.events[3].operation == TETRACHEILOSTOMA_POLY_WRITE && events.events[3].channel == 0 && events.events[3].value == 9);
    CHECK(events.events[4].operation == TETRACHEILOSTOMA_POLY_WRITE && events.events[4].channel == 1 && events.events[4].value == 19);
    CHECK(events.events[5].operation == TETRACHEILOSTOMA_POLY_MIXER && events.events[5].value == 2);
    CHECK(events.events[6].operation == TETRACHEILOSTOMA_POLY_WRITE && events.events[6].value == 0);
    for (size_t i = 1; i < events.count; ++i) CHECK(events.events[i].timestamp_ns >= events.events[i-1].timestamp_ns);
    return 0;
}
