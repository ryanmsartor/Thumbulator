// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include "replay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

typedef struct {
    unsigned frames;
    uint8_t last_pixel;
    bool succeed;
    uint32_t buttons;
    const uint32_t *button_sequence;
    size_t button_sequence_size;
    size_t button_sequence_index;
    const tetracheilostoma_config *nested_config;
    tetracheilostoma_status nested_status;
} present_state;

static bool present(void *context, const thumby_framebuffer *buffer)
{
    present_state *state = context;
    ++state->frames;
    state->last_pixel = buffer->pixels[THUMBY_FRAMEBUFFER_SIZE - 1];
    if (state->button_sequence_index < state->button_sequence_size)
        state->buttons = state->button_sequence[state->button_sequence_index++];
    if (state->nested_config != NULL)
        state->nested_status = tetracheilostoma_run(state->nested_config, "raise Exception()");
    return state->succeed;
}

static bool buttons(void *context, uint32_t *mask)
{
    present_state *state = context;
    *mask = state->buttons;
    return state->succeed;
}

static bool reset_buttons(void *context, uint32_t *mask)
{
    present_state *state = context;
    if (state->button_sequence_index < state->button_sequence_size)
        state->buttons = state->button_sequence[state->button_sequence_index++];
    *mask = state->buttons;
    return state->succeed;
}

typedef struct {
    unsigned frames;
    bool valid;
} game_state;

typedef struct {
    bool connected;
    uint8_t sent[512], received[512];
    size_t sent_length, received_length;
} link_state;

static bool link_send(void *context, const uint8_t *data, size_t length)
{
    link_state *state = context;
    if (!state->connected || length > sizeof(state->sent)) return false;
    memcpy(state->sent, data, length);
    state->sent_length = length;
    return true;
}

static bool link_receive(void *context, uint8_t *data, size_t capacity, size_t *length)
{
    link_state *state = context;
    if (!state->connected || state->received_length == 0 ||
        state->received_length > capacity) return false;
    memcpy(data, state->received, state->received_length);
    *length = state->received_length;
    state->received_length = 0;
    return true;
}

static bool link_connected(void *context)
{
    return ((link_state *)context)->connected;
}

static bool game_present(void *context, const thumby_framebuffer *buffer)
{
    game_state *state = context;
    uint32_t image[THUMBY_WIDTH * THUMBY_HEIGHT];
    size_t i;
    if (state->frames >= 3 ||
        !thumby_framebuffer_xrgb8888(buffer, image, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT))
        return false;
    for (i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i) {
        uint32_t expected = i == state->frames ? UINT32_C(0x00ffffff) : 0;
        if (image[i] != expected) state->valid = false;
    }
    ++state->frames;
    return true;
}

static bool game_buttons(void *context, uint32_t *mask)
{
    game_state *state = context;
    *mask = state->frames == 0 ? 0 :
            state->frames < 3 ? THUMBULATOR_BUTTON_RIGHT : THUMBULATOR_BUTTON_B;
    return true;
}

static bool interrupt_after_jumps(void *context)
{
    unsigned *remaining = context;
    if (*remaining == 0) return false;
    --*remaining;
    return true;
}

static bool interrupt_once(void *context)
{
    unsigned *remaining = context;
    if (*remaining == 0) {
        *remaining = 1;
        return false;
    }
    return true;
}

static bool fps_present(void *context, const thumby_framebuffer *buffer)
{
    unsigned *reads = context;
    (void)reads;
    (void)buffer;
    return true;
}

static bool fps_buttons(void *context, uint32_t *mask)
{
    unsigned *reads = context;
    *mask = (*reads)++ == 0 ? THUMBULATOR_BUTTON_A : 0;
    return true;
}

static bool record_tone(void *context, uint32_t frequency, uint32_t duration)
{
    unsigned *calls = context;
    if (frequency != 1000 || duration != 50) return false;
    ++*calls;
    return true;
}

static bool record_stop(void *context)
{
    unsigned *calls = context;
    *calls += 10;
    return true;
}

static bool capture_frame(void *context, const thumby_framebuffer *buffer)
{
    *(thumby_framebuffer *)context = *buffer;
    return true;
}

static int test_audio(void)
{
    thumby_framebuffer buffer;
    unsigned calls = 0;
    tetracheilostoma_config config = { .framebuffer = &buffer, .context = &calls };
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "try:\n"
          "    thumby.audio.play(1000, 50)\n"
          "    assert False\n"
          "except NotImplementedError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    config.play_tone = record_tone;
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "from thumbyAudio import audio\n"
          "assert audio is thumby.audio\n"
          "audio.play(1000, 50)\n"
          "try:\n"
          "    audio.play(0, 50)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n"
          "try:\n"
          "    audio.play(1000, 51)\n"
          "    assert False\n"
          "except RuntimeError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    CHECK(calls == 1);
    config.stop_tone = record_stop;
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "thumby.audio.play(1000, 50)\n"
          "thumby.audio.play(80000, 50)\n") == TETRACHEILOSTOMA_OK);
    CHECK(calls == 12);
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "a = thumby.audio\n"
          "a.setEnabled(0)\n"
          "assert a.enabled == 0\n"
          "a.play(1000, 50)\n"
          "a.playBlocking(1000, 1)\n"
          "a.playBlocking(1000, -1)\n"
          "a.setEnabled()\n"
          "assert a.enabled == 1\n"
          "a.play(1000, 50)\n") == TETRACHEILOSTOMA_OK);
    CHECK(calls == 13);
    return 0;
}

static int test_fps(void)
{
    thumby_framebuffer buffer;
    unsigned reads = 0;
    struct timespec start, end;
    tetracheilostoma_config config = { .framebuffer = &buffer, .present = fps_present,
                                         .buttons = fps_buttons, .context = &reads };
    CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "d = thumby.display\n"
          "d.frameRate = 20\n"
          "d.update()\n"
          "d.update()\n"
          "assert thumby.buttonA.justPressed()\n"
          "try:\n"
          "    d.setFPS(0.000000001)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n"
          "d.setFPS(0)\n") == TETRACHEILOSTOMA_OK);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
    CHECK((end.tv_sec - start.tv_sec) * 1000000000LL + end.tv_nsec - start.tv_nsec >= 45000000LL);
    CHECK(reads > 6);
    return 0;
}

static int test_interrupt(void)
{
    thumby_framebuffer buffer;
    unsigned remaining = 20;
    tetracheilostoma_config config = { .framebuffer = &buffer, .context = &remaining,
                                         .poll = interrupt_after_jumps };
    CHECK(tetracheilostoma_run(&config, "while True:\n    pass\n") == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(remaining == 0);
    config.poll = interrupt_once;
    CHECK(tetracheilostoma_run(&config,
          "try:\n    while True:\n        pass\n"
          "except KeyboardInterrupt:\n    raise ValueError('not an interruption')\n") ==
          TETRACHEILOSTOMA_EXCEPTION);
    config.poll = NULL;
    CHECK(tetracheilostoma_run(&config, "assert 1 + 1 == 2") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_game_loop(void)
{
    static const char script[] =
        "import thumby\n"
        "x = 0\n"
        "while not thumby.buttonB.pressed():\n"
        "    thumby.display.fill(0)\n"
        "    thumby.display.setPixel(x, 0, 1)\n"
        "    thumby.display.update()\n"
        "    if thumby.buttonR.pressed():\n"
        "        x += 1\n";
    thumby_framebuffer buffer;
    game_state state = { 0, true };
    tetracheilostoma_config config = { &buffer, game_present, game_buttons, &state };
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(tetracheilostoma_run_source(&config, "game.py", script, sizeof(script) - 1) ==
          TETRACHEILOSTOMA_OK);
    CHECK(state.frames == 3 && state.valid);
    return 0;
}

static int test_native_decorator_fallback(void)
{
    static const char source[] =
        "doc = '''\n"
        "@micropython.native\n"
        "'''\n"
        "assert doc.strip() == '@micropython.native'\n"
        "@micropython.native # use bytecode on the host\n"
        "def add(left, right):\n"
        "    return left + right\n"
        "class Calculator:\n"
        "    @micropython.native\n"
        "    def multiply(self, left, right):\n"
        "        return left * right\n"
        "assert add(2, 3) == 5\n"
        "assert Calculator().multiply(4, 5) == 20\n";
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run_source(&config, "native_fallback.py", source, sizeof(source) - 1) ==
          TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_viper_buffers(void)
{
    thumby_framebuffer buffer = {0};
    tetracheilostoma_config config = { .framebuffer = &buffer };
    static const char source[] =
        "import thumby, gc\n"
        "from array import array\n"
        "import machine, time\n"
        "timer = ptr32(0x40054028)\n"
        "assert int(timer) == 0x40054028 and int(ptr32(timer)) == 0x40054028\n"
        "start = timer[0]\n"
        "time.sleep_ms(2)\n"
        "elapsed = (timer[0] - start) & 0xffffffff\n"
        "assert 1000 <= elapsed < 1000000\n"
        "before = timer[0]\n"
        "middle = machine.mem32[0x40054028]\n"
        "after = timer[0]\n"
        "assert ((middle - before) & 0xffffffff) <= ((after - before) & 0xffffffff)\n"
        "try: timer[0] = 1\n"
        "except IndexError: pass\n"
        "else: raise AssertionError\n"
        "try: machine.mem32[0x40054028] = 1\n"
        "except NotImplementedError: pass\n"
        "else: raise AssertionError\n"
        "try: timer[1]\n"
        "except IndexError: pass\n"
        "else: raise AssertionError\n"
        "try: ptr8(0x40054028)\n"
        "except ValueError: pass\n"
        "else: raise AssertionError\n"
        "storage = array('l', [0, 0, 0, 0])\n"
        "addresses = array('P', [0, 0])\n"
        "base = int(ptr(storage))\n"
        "assert int(ptr(storage)) == base and uint(ptr(storage)) == base and uint(-1) == 0xffffffff\n"
        "ptr32(addresses)[0] = base + 4\n"
        "gc.collect()\n"
        "ptr32(addresses[0])[0] = 0xfffffffe\n"
        "assert storage[1] == -2 and ptr32(storage)[1] == 0xfffffffe\n"
        "ptr8(base + 8)[2] = 0x12\n"
        "assert ptr32(storage)[2] == 0x120000\n"
        "ptr8(base + 8)[3] = 0x80\n"
        "assert storage[2] == -2146304000\n"
        "assert int(ptr8(base + 8)) == base + 8\n"
        "try: ptr32(0xdeadbeef)\n"
        "except ValueError: pass\n"
        "else: raise AssertionError\n"
        "@micropython.viper\n"
        "def transfer(data):\n"
        "    ptr16(data)[1] = 0x1234\n"
        "    ptr8(thumby.display.display.buffer)[0] = ptr8(data)[2]\n"
        "    return ptr32(data)[0]\n"
        "assert transfer(bytearray(4)) == 0x12340000\n"
        "@micropython.viper\n"
        "def bounded(data:ptr8, other:ptr16, third:ptr32, n:int):\n"
        "    return data[-1], data[0], data[n], other[0], third[0]\n"
        "assert bounded(bytearray([7]), bytearray([1, 2]), bytearray([3, 0, 0, 0]), 1) == (0, 7, 0, 513, 3)\n"
        "assert ptr8(bytearray([7]))[-1] == 0\n"
        "p = ptr16(bytearray(3))\n"
        "gc.collect()\n"
        "for i in (-1, 1):\n"
        "    try: p[i] = 42\n"
        "    except IndexError: continue\n"
        "    raise AssertionError\n"
        "thumby.display.setFPS(30)\n"
        "assert thumby.display.frameRate == 30\n";
    CHECK(tetracheilostoma_run(&config, source) == TETRACHEILOSTOMA_OK);
    CHECK(buffer.pixels[0] == 0x34);
    return 0;
}

static int test_viper_shift_primitives(void)
{
    static const char source[] =
        "assert _tetra_viper_lshift(1, -1, False) == 0\n"
        "assert _tetra_viper_lshift(1, 256, False) == 1\n"
        "assert _tetra_viper_lshift(1, 31, False) == -2147483648\n"
        "assert _tetra_viper_lshift(1, 31, True) == 2147483648\n"
        "assert _tetra_viper_rshift(-2, 1, False) == -1\n"
        "assert _tetra_viper_rshift(4294967294, 1, True) == 2147483647\n"
        "assert _tetra_viper_rshift(-2, 32, False) == -1\n"
        "assert _tetra_viper_rshift(4294967294, 32, True) == 0\n"
        "try:\n"
        "    1 << -1\n"
        "except ValueError:\n"
        "    pass\n"
        "else:\n"
        "    raise AssertionError\n";
    thumby_framebuffer buffer = {0};
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run_source(&config, "viper_shift_primitives.py", source,
                                      sizeof(source) - 1) == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_viper_smoothstep_reference(void)
{
    static const char source[] =
        "def smoothstep_f10(x_f10):\n"
        "    if x_f10 < 0:\n"
        "        return 0\n"
        "    if x_f10 > 1024:\n"
        "        return 1024\n"
        "    x2_f20 = x_f10 * x_f10\n"
        "    x3_f20 = (x2_f20 * x_f10 + 0x200) >> 10\n"
        "    return (3 * x2_f20 - 2 * x3_f20 + 0x200) >> 10\n"
        "cases = ((-1, 0), (0, 0), (1, 0), (256, 160), (512, 512),\n"
        "         (768, 864), (1023, 1024), (1024, 1024), (1025, 1024))\n"
        "for value, expected in cases:\n"
        "    assert smoothstep_f10(value) == expected\n";
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    /* Ordinary-bytecode reference for later comparison with Viper semantics. */
    CHECK(tetracheilostoma_run_source(&config, "viper_smoothstep_reference.py", source,
                                      sizeof(source) - 1) == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_machine_reset(void)
{
    static const uint32_t sequence[] = { 0, THUMBULATOR_BUTTON_A };
    thumby_framebuffer buffer = { 0 };
    present_state state = { .succeed = true, .button_sequence = sequence,
                            .button_sequence_size = sizeof(sequence) / sizeof(sequence[0]) };
    tetracheilostoma_config config = { .framebuffer = &buffer, .present = present,
                                         .buttons = reset_buttons, .context = &state };
    CHECK(tetracheilostoma_run(&config,
          "import machine\n"
          "import thumby\n"
          "import thumbyHardware\n"
          "assert thumby.reset is machine.reset\n"
          "assert thumby.reset is thumbyHardware.reset\n"
          "if not thumby.buttonA.pressed():\n"
          "    thumby.reset()\n"
          "thumby.display.setPixel(0, 0, 1)\n"
          "thumby.display.update()\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.frames == 1 && buffer.pixels[0] == 1);
    CHECK(state.button_sequence_index == 2);
    return 0;
}

static int test_machine_soft_reset(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import soft_reset\n"
          "soft_reset()\n"
          "raise ValueError('execution continued after soft_reset')\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_link_api(void)
{
    thumby_framebuffer buffer = { 0 };
    link_state state = { 0 };
    memcpy(state.received, "hello", 5);
    state.received_length = 5;
    tetracheilostoma_config config = {
        .framebuffer = &buffer, .context = &state,
        .link_send = link_send, .link_receive = link_receive,
        .link_connected = link_connected
    };
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "from thumbyLink import link\n"
          "assert link is thumby.link\n"
          "link.init()\n"
          "assert link.send(b'abc') is False and link.receive() is None\n") ==
          TETRACHEILOSTOMA_OK);
    state.connected = true;
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "assert thumby.link.send(b'abc') is True\n"
          "assert thumby.link.receive() == b'hello'\n"
          "assert thumby.link.receive() is None\n"
          "try: thumby.link.send(bytes(513))\n"
          "except ValueError: pass\n"
          "else: raise AssertionError\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.sent_length == 3 && memcmp(state.sent, "abc", 3) == 0 &&
          state.received_length == 0);
    return 0;
}

static int test_deterministic_random(void)
{
    static const char source[] =
        "import random, thumby\n"
        "random.seed(None)\n"
        "for i in range(360):\n"
        "    thumby.display.display.buffer[i] = random.getrandbits(8)\n"
        "thumby.display.update()\n";
    thumby_framebuffer first, second, different;
    tetracheilostoma_config config = {
        .framebuffer = &first, .present = capture_frame, .context = &first,
        .random_seed = UINT64_C(0x123456789abcdef0)
    };
    CHECK(tetracheilostoma_run_source(&config, "random.py", source,
                                      sizeof(source) - 1) == TETRACHEILOSTOMA_OK);
    config.framebuffer = &second;
    config.context = &second;
    CHECK(tetracheilostoma_run_source(&config, "random.py", source,
                                      sizeof(source) - 1) == TETRACHEILOSTOMA_OK);
    if (memcmp(first.pixels, second.pixels, sizeof(first.pixels)) != 0) {
        fprintf(stderr, "random hashes: %016llx %016llx\n",
                (unsigned long long)tetracheilostoma_replay_hash(first.pixels, sizeof(first.pixels)),
                (unsigned long long)tetracheilostoma_replay_hash(second.pixels, sizeof(second.pixels)));
        return 1;
    }
    config.framebuffer = &different;
    config.context = &different;
    config.random_seed ^= UINT64_C(0xfedcba9876543210);
    CHECK(tetracheilostoma_run_source(&config, "random.py", source,
                                      sizeof(source) - 1) == TETRACHEILOSTOMA_OK);
    CHECK(memcmp(first.pixels, different.pixels, sizeof(first.pixels)) != 0);
    return 0;
}

static int test_machine_unique_id_is_unsupported(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import unique_id\n"
          "try:\n"
          "    unique_id()\n"
          "    assert False\n"
          "except NotImplementedError as error:\n"
          "    assert 'board identity' in str(error)\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_machine_mem_is_unsupported(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import mem8, mem16, mem32\n"
          "for mem in (mem8, mem16):\n"
          "    try:\n"
          "        mem[0xD0000010]\n"
          "        assert False\n"
          "    except NotImplementedError:\n"
          "        pass\n"
          "    try:\n"
          "        mem[0xD0000010] = 4\n"
          "        assert False\n"
          "    except NotImplementedError:\n"
          "        pass\n"
          "try:\n"
          "    mem32[0x40050080]\n"
          "    assert False\n"
          "except NotImplementedError:\n"
          "    pass\n"
          "try:\n"
          "    mem32[0x40050080] = 1\n"
          "    assert False\n"
          "except NotImplementedError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_machine_mem_sio_gpio_out(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import mem32\n"
          "out = 0xD0000010\n"
          "mem32[out] = 4\n"
          "assert mem32[out] == 4\n"
          "mem32[0xD0000014] = 8\n"
          "assert mem32[out] == 12\n"
          "mem32[0xD0000018] = 4\n"
          "assert mem32[out] == 8\n"
          "mem32[0xD000001C] = 8\n"
          "assert mem32[out] == 0\n"
          "try:\n"
          "    mem32[out + 1]\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_machine_adc(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import ADC, Pin\n"
          "adc = ADC(26)\n"
          "assert adc.read_u16() == 36000\n"
          "assert 0 <= adc.read_u16() <= 65535\n"
          "assert ADC(Pin(27)).read_u16() == 36000\n"
          "assert ADC(id=29).read_u16() == 36000\n"
          "try:\n"
          "    ADC(25)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_machine_button_pin(void)
{
    static const uint32_t sequence[] = { THUMBULATOR_BUTTON_A, 0 };
    thumby_framebuffer buffer = {0};
    present_state state = { .succeed = true, .button_sequence = sequence, .button_sequence_size = 2 };
    tetracheilostoma_config config = { .framebuffer = &buffer, .present = present, .buttons = buttons, .context = &state };
    CHECK(tetracheilostoma_run(&config,
          "import machine, thumby\n"
          "p = machine.Pin(27, machine.Pin.IN, machine.Pin.PULL_UP)\n"
          "assert p() == 1\n"
          "thumby.display.update()\n"
          "assert p.value() == 0\n"
          "thumby.display.update()\n"
          "assert p() == 1\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

typedef struct {
    unsigned calls;
    uint64_t timeout_ns[4];
} idle_state;

static void record_idle(void *context, uint64_t timeout_ns)
{
    idle_state *state = context;
    if (state->calls < sizeof(state->timeout_ns) / sizeof(state->timeout_ns[0]))
        state->timeout_ns[state->calls] = timeout_ns;
    ++state->calls;
}

static int test_machine_idle(void)
{
    thumby_framebuffer buffer;
    idle_state state = { 0 };
    tetracheilostoma_config config = { .framebuffer = &buffer, .context = &state, .idle = record_idle };
    CHECK(tetracheilostoma_run(&config,
          "import machine\n"
          "machine.idle()\n"
          "timer = machine.Timer(-1)\n"
          "machine.idle()\n"
          "timer.init(period=5000, callback=lambda t: None)\n"
          "machine.idle()\n"
          "timer.deinit()\n"
          "machine.idle()\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.calls == 4);
    CHECK(state.timeout_ns[0] == UINT64_MAX && state.timeout_ns[1] == UINT64_MAX);
    CHECK(state.timeout_ns[2] > 0 && state.timeout_ns[2] <= UINT64_C(5000000000));
    CHECK(state.timeout_ns[3] == UINT64_MAX);
    return 0;
}

typedef struct {
    unsigned calls;
    uint32_t buttons;
} idle_input_state;

static bool idle_input_buttons(void *context, uint32_t *buttons)
{
    *buttons = ((idle_input_state *)context)->buttons;
    return true;
}

static void idle_input_wake(void *context, uint64_t timeout_ns)
{
    idle_input_state *state = context;
    (void)timeout_ns;
    ++state->calls;
    state->buttons = THUMBULATOR_BUTTON_A;
}

static int test_machine_idle_input(void)
{
    thumby_framebuffer buffer;
    idle_input_state state = { 0 };
    tetracheilostoma_config config = {
        .framebuffer = &buffer, .buttons = idle_input_buttons, .context = &state, .idle = idle_input_wake
    };
    CHECK(tetracheilostoma_run(&config,
          "import machine, thumby\n"
          "while not thumby.buttonA.justPressed():\n"
          "    machine.idle()\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.calls == 1 && state.buttons == THUMBULATOR_BUTTON_A);
    return 0;
}

static int test_machine_timer(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import Timer\n"
          "timer = Timer(-1)\n"
          "ticks = 0\n"
          "def tick(t):\n"
          "    global ticks\n"
          "    assert t is timer\n"
          "    ticks += 1\n"
          "    if ticks == 3:\n"
          "        t.deinit()\n"
          "timer.init(mode=Timer.PERIODIC, period=1, callback=tick)\n"
          "while ticks < 3:\n"
          "    pass\n"
          "assert ticks == 3\n"
          "fired = []\n"
          "timer.init(mode=Timer.ONE_SHOT, freq=1000, callback=lambda t: fired.append(t))\n"
          "while not fired:\n"
          "    pass\n"
          "assert fired == [timer]\n"
          "import time, _thread\n"
          "owner = _thread.get_ident()\n"
          "running = True\n"
          "done = False\n"
          "busy = False\n"
          "overlap = False\n"
          "count = 0\n"
          "def background():\n"
          "    global done\n"
          "    while running: pass\n"
          "    done = True\n"
          "def slow(t):\n"
          "    global busy, overlap, count\n"
          "    assert _thread.get_ident() == owner\n"
          "    if busy: overlap = True\n"
          "    busy = True\n"
          "    until = time.ticks_add(time.ticks_ms(), 4)\n"
          "    while time.ticks_diff(until, time.ticks_ms()) > 0: pass\n"
          "    busy = False\n"
          "    count += 1\n"
          "    if count == 2: t.deinit()\n"
          "_thread.start_new_thread(background, ())\n"
          "timer.init(mode=Timer.PERIODIC, period=1, callback=slow)\n"
          "while count < 2: pass\n"
          "running = False\n"
          "while not done: pass\n"
          "assert not overlap\n"

          "try:\n"
          "    timer.init(period=0, callback=tick)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n"
          "try:\n"
          "    timer.init(period=18446744073710, callback=tick)\n"
          "    assert False\n"
          "except (ValueError, OverflowError):\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

typedef struct {
    unsigned starts;
    unsigned stops;
    uint32_t frequency;
    uint32_t duration;
} pwm_state;

static bool pwm_play(void *context, uint32_t frequency, uint32_t duration)
{
    pwm_state *state = context;
    ++state->starts;
    state->frequency = frequency;
    state->duration = duration;
    return true;
}

static bool pwm_stop(void *context)
{
    ++((pwm_state *)context)->stops;
    return true;
}

static int test_machine_pwm(void)
{
    thumby_framebuffer buffer;
    pwm_state state = { 0 };
    tetracheilostoma_config config = { .framebuffer = &buffer, .context = &state,
                                         .play_tone = pwm_play, .stop_tone = pwm_stop };
    CHECK(tetracheilostoma_run(&config,
          "from machine import PWM, Pin\n"
          "speaker = PWM(Pin(28))\n"
          "assert speaker.freq() == 5000 and speaker.duty_u16() == 0\n"
          "speaker.freq(120000)\n"
          "speaker.duty_u16(32768)\n"
          "assert speaker.freq() == 120000 and speaker.duty_u16() == 32768\n"
          "speaker.duty_u16(65535)\n"
          "speaker.duty_u16(0)\n"
          "speaker.freq(440)\n"
          "speaker.duty_u16(32768)\n"
          "speaker.deinit()\n"
          "try:\n"
          "    speaker.freq()\n"
          "    assert False\n"
          "except RuntimeError:\n"
          "    pass\n"
          "speaker.init(freq=1000, duty_u16=2)\n"
          "other = PWM(Pin(1), freq=600, duty_u16=32768)\n"
          "other.deinit()\n"
          "try:\n"
          "    speaker.duty_u16(65536)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n"
          "speaker.deinit()\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.starts == 2 && state.stops == 2);
    CHECK(state.frequency == 1000 && state.duration == UINT32_MAX);
    return 0;
}

static int test_machine_uart(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(tetracheilostoma_run(&config,
          "from machine import UART, Pin\n"
          "uart = UART(0, baudrate=115200, rx=Pin(1, Pin.IN), tx=Pin(0, Pin.OUT),\n"
          "            timeout=0, txbuf=164, rxbuf=328)\n"
          "assert uart.any() == 0\n"
          "assert uart.read(1) is None and uart.read() is None\n"
          "target = bytearray([0x55, 0xaa])\n"
          "assert uart.readinto(target) is None and target == bytearray([0x55, 0xaa])\n"
          "assert uart.readinto(target, 1) is None and target == bytearray([0x55, 0xaa])\n"
          "assert uart.write(bytearray([0x80, 0x81])) == 2\n"
          "assert uart.write(b'') == 0 and uart.txdone()\n"
          "uart.init(baudrate=9600, timeout=1)\n"
          "uart.flush()\n"
          "uart.deinit()\n"
          "assert uart.any() == 0\n") == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_sprite(void)
{
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "from thumbyGrayscale import Sprite as GraySprite\n"
          "gray = GraySprite(1, 8, bytearray([1]), key=1, x=2, mirrorY=True)\n"
          "assert gray.key == 1 and gray.x == 2 and gray.mirrorY\n"
          "planes = [bytearray([1]), bytearray([2])]\n"
          "gray = GraySprite(width=1, height=8, bitmapData=planes, y=4, mirrorX=True)\n"
          "assert gray.bitmap is planes and gray.y == 4 and gray.mirrorX\n"
          "try: GraySprite(1, 8, bytearray([1]), unknown=2)\n"
          "except TypeError: pass\n"
          "else: raise AssertionError\n"
          "from thumbySprite import Sprite\n"
          "assert thumby.Sprite is Sprite\n"
          "data = bytearray([1, 0, 0, 2])\n"
          "s = Sprite(2, 2, data, 3, 4, 0, True, False)\n"
          "assert s.frameCount == 2 and s.getFrame() == 0\n"
          "thumby.display.drawSprite(s)\n"
          "assert thumby.display.getPixel(4, 4)\n"
          "s.setFrame(3)\n"
          "assert s.getFrame() == 1\n"
          "thumby.display.drawSprite(s)\n"
          "assert thumby.display.getPixel(3, 5)\n"
          "s.setFrame(-1)\n"
          "assert s.getFrame() == 1\n"
          "data[3] = 1\n"
          "assert s.bitmap[1] == 1\n"
    ) == TETRACHEILOSTOMA_OK);
    return 0;
}

static int test_text(void)
{
    static const uint8_t font[] = { 0, 0, 0, 0, 0, 3, 2, 0, 0, 0 };
    static const uint8_t custom[] = { 0, 0, 1, 2 };
    static const tetracheilostoma_font fonts[] = { { "/lib/custom.bin", custom, sizeof(custom) } };
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "try:\n"
          "    thumby.display.drawText('!', 0, 0, 1)\n"
          "    assert False\n"
          "except NotImplementedError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    config.default_font = font;
    config.default_font_length = sizeof(font) - 1;
    CHECK(tetracheilostoma_run(&config, "") == TETRACHEILOSTOMA_INVALID_ARGUMENT);
    config.default_font_length = sizeof(font);
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "d = thumby.display\n"
          "d.drawText('!', -1, 0, 1)\n"
          "assert d.getPixel(0, 1) and not d.getPixel(0, 0)\n"
          "d.drawText('!', 0, 0, 1)\n"
          "d.drawText('!', 0, 0, 0)\n"
          "assert not d.getPixel(0, 0) and not d.getPixel(0, 1)\n"
          "d.textHeight = 10\n"
          "d.drawText('!', 0, 0, 1)\n"
          "assert d.getPixel(0, 0) and not d.getPixel(0, 8)\n"
          "d.setPixel(0, 9, 1)\n"
          "d.drawText('!', 0, 0, 0)\n"
          "assert d.getPixel(0, 9) and not d.getPixel(0, 0)\n") == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_run(&config,
          "import thumby, io, gc\n"
          "d = thumby.display\n"
          "d.textBitmapFile = io.BytesIO(bytes([0, 0, 1, 2]))\n"
          "d.textWidth, d.textHeight, d.textSpaceWidth, d.textCharCount = 2, 2, 1, 2\n"
          "d.textBitmap = bytearray(2)\n"
          "gc.collect()\n"
          "d.fill(0)\n"
          "d.display.buffer[0] = 128\n"
          "assert d.getPixel(0, 7)\n"
          "d.setPixel(0, 6, 1)\n"
          "assert d.display.buffer[0] == 192\n"
          "d.drawText('!!', 0, 0, 1)\n"
          "assert d.getPixel(0, 0) and d.getPixel(1, 1) and d.getPixel(3, 0)\n"
          "assert d.textBitmap == bytearray([1, 2]) and d.textBitmapFile.tell() == 4\n"
          "d.textCharCount = 3\n"
          "try:\n"
          "    d.drawText('\"', 0, 0, 1)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    config.fonts = fonts;
    config.font_count = 1;
    CHECK(tetracheilostoma_run(&config,
          "import thumby, thumbyGrayscale, gc\n"
          "with thumbyGrayscale.display as screen: assert screen is thumby.display\n"
          "try:\n"
          "    with thumbyGrayscale.display: raise ValueError('context')\n"
          "except ValueError: pass\n"
          "else: assert False\n"
          "assert thumbyGrayscale.display.show is thumby.display.display.show\n"
          "assert thumbyGrayscale.buttonA is thumby.buttonA\n"
          "assert thumbyGrayscale.buttonB is thumby.buttonB\n"
          "assert thumbyGrayscale.buttonU is thumby.buttonU\n"
          "assert thumbyGrayscale.buttonD is thumby.buttonD\n"
          "assert thumbyGrayscale.buttonL is thumby.buttonL\n"
          "assert thumbyGrayscale.buttonR is thumby.buttonR\n"
          "d = thumby.display\n"
          "d.setFont('/lib/custom.bin', 2, 2, 1)\n"
          "gc.collect()\n"
          "assert d.textWidth == 2 and d.textHeight == 2 and d.textCharCount == 2\n"
          "d.fill(0)\n"
          "d.drawText('!', 0, 0, 1)\n"
          "assert d.getPixel(0, 0) and d.getPixel(1, 1)\n"
          "try:\n"
          "    d.setFont('/missing', 5, 7, 1)\n"
          "    assert False\n"
          "except OSError:\n"
          "    pass\n"
          "assert d.textWidth == 2\n"
          "try:\n"
          "    d.setFont('/lib/custom.bin', 3, 2, 1)\n"
          "    assert False\n"
          "except ValueError:\n"
          "    pass\n"
          "assert d.textWidth == 2\n"
          "d.setFont('/lib/font5x7.bin', 5, 7, 1)\n"
          "assert d.textWidth == 5\n") == TETRACHEILOSTOMA_OK);
    {
        size_t length = 1100000;
        uint8_t *large = calloc(length, 1);
        tetracheilostoma_font large_font = { "/lib/large.bin", large, length };
        CHECK(large != NULL);
        config.fonts = &large_font;
        CHECK(tetracheilostoma_run(&config,
              "import thumby\n"
              "d = thumby.display\n"
              "try:\n"
              "    d.setFont('/lib/large.bin', 1100000, 7, 1)\n"
              "    assert False\n"
              "except MemoryError:\n"
              "    pass\n"
              "assert d.textWidth == 5 and d.textBitmapFile is None\n"
              "d.drawText('!', 0, 0, 1)\n") == TETRACHEILOSTOMA_OK);
        free(large);
    }
    return 0;
}

int main(void)
{
    thumby_framebuffer buffer;
    present_state state = { .succeed = true };
    tetracheilostoma_config config = { &buffer, present, buttons, &state };
    CHECK(thumby_framebuffer_fill(&buffer, 0));
    CHECK(tetracheilostoma_run(NULL, "") == TETRACHEILOSTOMA_INVALID_ARGUMENT);
    CHECK(tetracheilostoma_run(&config, NULL) == TETRACHEILOSTOMA_INVALID_ARGUMENT);
    CHECK(tetracheilostoma_run(&config, "assert sum(range(10)) == 45") == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_run(&config,
          "import framebuf as f, gc\n"
          "for fmt, size in ((f.MONO_VLSB, 16), (f.MONO_HLSB, 16), (f.MONO_HMSB, 16), (f.GS2_HMSB, 32), (f.GS4_HMSB, 64), (f.GS8, 128), (f.RGB565, 256)):\n"
          "    try: f.FrameBuffer(bytearray(size-1), 16, 8, fmt)\n"
          "    except ValueError: pass\n"
          "    else: assert False\n"
          "    data=bytearray(size); fb=f.FrameBuffer(data, 16, 8, fmt)\n"
          "    fb.fill(0); fb.pixel(1, 2, 1); assert fb.pixel(1, 2) == 1\n"
          "    fb.scroll(100000, 0); assert fb.pixel(1, 2) == 1\n"
          "    gc.collect(); fb.rect(0, 0, 4, 4, 1)\n"
          "    data[:] = b''\n"
          "    try: fb.fill(0)\n"
          "    except ValueError: pass\n"
          "    else: assert False\n"
          "try: f.FrameBuffer(bytearray(4), 8, 8, f.MONO_VLSB, 7)\n"
          "except ValueError: pass\n"
          "else: assert False\n"
          "try: f.FrameBuffer(memoryview(bytearray(8)),8,8,f.MONO_VLSB)\n"
          "except TypeError: pass\n"
          "else: assert False\n"
          "src=f.FrameBuffer(bytearray([255]*8),8,8,f.MONO_VLSB)\n"
          "dst=f.FrameBuffer(bytearray(8),8,8,f.MONO_VLSB)\n"
          "dst.blit(src,0,0); assert dst.pixel(7,7) == 1\n"
          "dst.scroll(1,0); assert dst.pixel(7,7) == 1\n"
          "assert f.FrameBuffer1(bytearray(8),8,8).pixel(0,0) == 0\n") == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_run(&config,
          "import os, sys\n"
          "u = os.uname()\n"
          "assert len(u) == 5 and u.sysname == sys.platform\n"
          "assert u[2] == u.release == '.'.join(str(n) for n in sys.implementation.version)\n"
          "assert 'Tetracheilostoma' in u.machine and 'native host' in u.machine\n"
          "import re\n"
          "assert re.sub('/[^/]+/\\.\\./', '/', '/Games/a/../b') == '/Games/b'\n"
          "assert re.sub('a', 'x', 'banana', 2) == 'bxnxna'\n"
          "assert re.compile('(a)').sub(r'\\1!', 'cat') == 'ca!t'\n"
          "import random\n"
          "random.seed(123)\n"
          "first = random.getrandbits(30)\n"
          "random.seed(123)\n"
          "assert random.getrandbits(30) == first\n"
          "random.seed()\n"
          "random.seed(None)\n"
          "assert random.choice([42]) == 42\n"
          "assert random.randint(3, 3) == 3\n"
          "try:\n"
          "    random.choice([])\n"
          "    assert False\n"
          "except IndexError:\n"
          "    pass\n") == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_run(&config,
          "import errno\n"
          "try:\n"
          "    open('/definitely-not-a-thumbulator-file', 'rb')\n"
          "    assert False\n"
          "except OSError as e:\n"
          "    assert e.errno == errno.ENODEV\n") == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_run(&config, "raise ValueError('expected')") == TETRACHEILOSTOMA_EXCEPTION);
    {
        static const char source[] = "x=1\nassert False";
        static const char nul_source[] = { 'x', '=', '1', '\0', 'x', '=', '2' };
        CHECK(tetracheilostoma_run_source(&config, "game.py", source, 4) == TETRACHEILOSTOMA_OK);
        CHECK(tetracheilostoma_run_source(&config, "game.py", source, sizeof(source) - 1) ==
              TETRACHEILOSTOMA_EXCEPTION);
        CHECK(tetracheilostoma_run_source(&config, "game.py", nul_source, sizeof(nul_source)) ==
              TETRACHEILOSTOMA_INVALID_ARGUMENT);
        CHECK(tetracheilostoma_run_source(&config, "", source, sizeof(source)) ==
              TETRACHEILOSTOMA_INVALID_ARGUMENT);
        CHECK(tetracheilostoma_run_source(&config, "bad.py", "if", 2) ==
              TETRACHEILOSTOMA_EXCEPTION);
    }
    state.nested_config = &config;
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "d = thumby.display\n"
          "panel_buffer = d.display.buffer\n"
          "panel_shading = d.display.shading\n"
          "d.display.buffer = bytearray([1 for _ in range(360)])\n"
          "d.display.shading = bytearray([2 for _ in range(360)])\n"
          "assert d.display.buffer is panel_buffer and d.display.shading is panel_shading\n"
          "assert d.display.buffer[0] == 1 and d.display.shading[0] == 2\n"
          "try: d.display.buffer = bytearray(359)\n"
          "except ValueError: pass\n"
          "else: raise AssertionError\n"
          "assert d.display.buffer[0] == 1\n"
          "d.display.buffer = bytearray(360)\n"
          "d.display.shading = bytearray(360)\n"
          "assert d.width == 72 and d.height == 40\n"
          "d.fill(0)\n"
          "d.setPixel(71, 39, 1)\n"
          "d.setPixel(72, 0, 1)\n"
          "d.drawFilledRectangle(-1, 0, 3, 2, 1)\n"
          "assert d.getPixel(0, 0) and d.getPixel(1, 1) and not d.getPixel(2, 1)\n"
          "d.drawLine(4, 0, 6, 2, 1)\n"
          "d.drawRectangle(10, 0, 3, 3, 1)\n"
          "assert d.getPixel(5, 1) and d.getPixel(10, 1) and not d.getPixel(11, 1)\n"
          "d.blit(bytearray([1, 2]), 20, 5, 2, 2, 0, 0, 0)\n"
          "assert d.getPixel(20, 5) and d.getPixel(21, 6) and not d.getPixel(20, 6)\n"
          "d.fill(1)\n"
          "d.blit(bytearray([1]), 0, 0, 2, 9, -1, 0, 0)\n"
          "assert d.getPixel(0,0) == 1 and d.getPixel(1,0) == 0 and d.getPixel(0,8) == 0\n"
          "d.fill(1); d.blit(bytearray([1]), 0, 0, 2, 1, 0, 0, 0)\n"
          "assert d.getPixel(1,0) == 1\n"
          "d.fill(1); d.blit(bytearray([1]), 0, 0, 2, 1, -1, 1, 0)\n"
          "assert d.getPixel(0,0) == 0 and d.getPixel(1,0) == 1\n"
          "d.fill(0); d.blit((bytearray([1]), bytearray()), 0, 0, 2, 1, -1, 0, 0)\n"
          "assert d.getPixel(0,0) == 1 and d.getPixel(1,0) == 0\n"
          "d.fill(1); d.blit(bytearray([1]), -1, 0, 2, 1, -1, 0, 0)\n"
          "assert d.getPixel(0,0) == 0\n"
          "d.blit(bytearray([1]), 0, 0, 2147483647, 2147483647, -1, 0, 0)\n"
          "assert d.getPixel(0,0) == 1 and d.getPixel(1,0) == 0 and d.getPixel(0,8) == 0\n"
          "try: d.blit(bytearray(), 0, 0, -1, 1, -1, 0, 0)\n"
          "except ValueError: pass\n"
          "else: assert False\n"
          "d.fill(1); d.blitWithMask(bytearray([0]), 0, 0, 2, 1, -1, 0, 0, bytearray([1]))\n"
          "assert d.getPixel(0,0) == 0 and d.getPixel(1,0) == 1\n"
          "d.fill(0); d.setPixel(71,39,1)\n"
          "d.blitWithMask(bytearray([1]), 30, 0, 1, 2, 1, 0, 0, bytearray([3]))\n"
          "assert d.getPixel(30, 0) and not d.getPixel(30, 1)\n"
          "class Sprite:\n"
          "    pass\n"
          "s = Sprite()\n"
          "s.bitmap, s.x, s.y, s.width, s.height = bytearray([1, 2]), 40.9, 0, 2, 2\n"
          "s.key, s.mirrorX, s.mirrorY = -1, True, False\n"
          "d.drawSprite(s)\n"
          "assert d.getPixel(41, 0) and d.getPixel(40, 1) and not d.getPixel(40, 0)\n"
          "m = Sprite()\n"
          "s.bitmap[0] = 0\n"
          "m.bitmap = bytearray([1, 0])\n"
          "d.drawSpriteWithMask(s, m)\n"
          "assert not d.getPixel(41, 0) and d.getPixel(40, 1)\n"
          "assert d.getPixel(71, 39) == 1 and d.getPixel(-1, 0) == 0\n"
          "d.update()\n"
    ) == TETRACHEILOSTOMA_OK);
    CHECK(state.frames == 1 && state.last_pixel == 0x80);
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "d=thumby.display\n"
          "d.fill(0)\n"
          "d.display.invert(1)\n"
          "d.update()\n"
          "assert d.getPixel(71,39) == 0\n"
          "d.display.invert(0)\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.last_pixel == 0xff);
    state.frames = 1;
    CHECK(state.nested_status == TETRACHEILOSTOMA_BUSY);
    state.nested_config = NULL;
    state.buttons = THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_LEFT;
    CHECK(tetracheilostoma_run(&config,
          "import thumby, thumbyHardware, machine, sys\n"
          "assert sys.path.index('/lib') >= 0\n"
          "assert thumbyHardware.reset is machine.reset and thumbyHardware.__version__ == '2.0'\n"
          "assert thumbyHardware.swA is thumby.buttonA.pin and thumbyHardware.swB is thumby.buttonB.pin\n"
          "assert thumbyHardware.swU is thumby.buttonU.pin and thumbyHardware.swD is thumby.buttonD.pin\n"
          "assert thumbyHardware.swL is thumby.buttonL.pin and thumbyHardware.swR is thumby.buttonR.pin\n"
          "assert thumby.thumbyHardware is thumbyHardware and thumbyHardware.HWID == 0\n"
          "assert thumbyHardware.IDPin.value() == 1\n"
          "assert thumbyHardware.i2c is None and thumbyHardware.spi is None\n"
          "assert thumbyHardware.swBuzzer is not None\n"
          "thumbyHardware.swBuzzer.freq(440)\n"
          "thumbyHardware.swBuzzer.duty_u16(32768)\n"
          "thumbyHardware.swBuzzer.duty_u16(0)\n"
          "from thumbyGraphics import display\n"
          "import thumbyButton as buttons\n"
          "assert thumby.__version__ == '2.0'\n"
          "assert display is thumby.display and buttons.buttonA is thumby.buttonA\n"
          "assert buttons.actionPressed is thumby.actionPressed\n"
          "keys = [thumby.buttonA, thumby.buttonB, thumby.buttonU, thumby.buttonD, thumby.buttonL, thumby.buttonR]\n"
          "table = {b: i for i, b in enumerate(keys)}\n"
          "import gc; gc.collect()\n"
          "assert len(table) == 6 and table[buttons.buttonA] == 0\n"
          "assert all(table[b] == i for i, b in enumerate(keys))\n"
          "assert len(set(keys)) == 6 and thumby.buttonA != thumby.buttonB\n"
          "assert thumby.buttonA.pin.value() == 0 and thumby.buttonB.pin.value() == 1\n"
          "assert thumby.buttonL.pin.value() == 0 and thumby.buttonR.pin.value() == 1\n"
          "assert thumby.buttonU.pin.value() == 1 and thumby.buttonD.pin.value() == 1\n"          "p = machine.Pin(27, machine.Pin.IN, machine.Pin.PULL_UP)\n"
          "assert p() == 0 and p.value() == 0\n"
          "assert machine.Pin(24, machine.Pin.IN, machine.Pin.PULL_UP)() == 1\n"
          "assert machine.Pin(3, machine.Pin.IN, machine.Pin.PULL_UP).value() == 0\n"
          "out = machine.Pin(20, machine.Pin.OUT, value=1)\n"
          "assert out() == 1 and out(0) is None and out.value() == 0\n"
          "assert out.value(1) is None and out() == 1\n"
          "try: out(1, 2)\n"
          "except TypeError: pass\n"
          "else: raise AssertionError\n"

          "assert thumby.buttonA.pressed() and not thumby.buttonB.pressed()\n"
          "assert thumby.buttonL.pressed() and not thumby.buttonR.pressed()\n"
          "assert thumby.inputPressed() and thumby.actionPressed() and thumby.dpadPressed()\n"
    ) == TETRACHEILOSTOMA_OK);
    state.buttons = 1u << 8;
    CHECK(tetracheilostoma_run(&config, "import thumby\nthumby.buttonA.pressed()") ==
          TETRACHEILOSTOMA_EXCEPTION);
    state.buttons = 0;
    CHECK(tetracheilostoma_run(&config, "import thumby\nassert not thumby.inputPressed()") ==
          TETRACHEILOSTOMA_OK);
    {
        static const uint32_t sequence[] = { THUMBULATOR_BUTTON_A, 0, THUMBULATOR_BUTTON_A, 0,
                                             THUMBULATOR_BUTTON_UP };
        state.button_sequence = sequence;
        state.button_sequence_size = sizeof(sequence) / sizeof(sequence[0]);
        CHECK(tetracheilostoma_run(&config,
              "import thumby\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "assert thumby.actionJustPressed()\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "thumby.buttonA.update()\n"
              "thumby.display.update()\n"
              "thumby.buttonA.update()\n"
              "thumby.display.update()\n"
              "assert thumby.buttonA.justPressed()\n"
              "assert not thumby.buttonA.justPressed()\n"
              "thumby.display.update()\n"
              "assert thumby.dpadJustPressed()\n"
        ) == TETRACHEILOSTOMA_OK);
        state.button_sequence = NULL;
        state.button_sequence_size = state.button_sequence_index = 0;
        state.buttons = 0;
    }
    state.buttons = THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_B;
    CHECK(tetracheilostoma_run(&config,
          "import thumby\n"
          "assert thumby.inputJustPressed()\n"
          "assert thumby.actionJustPressed()\n"
          "assert not thumby.actionJustPressed()\n"
    ) == TETRACHEILOSTOMA_OK);
    state.buttons = 0;
    config.buttons = NULL;
    CHECK(tetracheilostoma_run(&config, "import thumby\nthumby.buttonA.pressed()") ==
          TETRACHEILOSTOMA_EXCEPTION);
    config.buttons = buttons;
    state.succeed = false;
    CHECK(tetracheilostoma_run(&config, "import thumby\nthumby.display.update()") ==
          TETRACHEILOSTOMA_EXCEPTION);
    CHECK(state.frames == 7);
    config.present = NULL;
    CHECK(tetracheilostoma_run(&config, "import thumby\nthumby.display.update()") ==
          TETRACHEILOSTOMA_EXCEPTION);
    return test_game_loop() || test_native_decorator_fallback() ||
           test_viper_buffers() || test_viper_shift_primitives() || test_viper_smoothstep_reference() || test_sprite() || test_text() ||
           test_audio() || test_fps() ||
           test_interrupt() || test_machine_reset() || test_machine_soft_reset() ||
           test_link_api() || test_deterministic_random() ||
           test_machine_unique_id_is_unsupported() || test_machine_mem_is_unsupported() ||
           test_machine_mem_sio_gpio_out() ||
           test_machine_adc() || test_machine_button_pin() || test_machine_idle() ||
           test_machine_idle_input() || test_machine_timer() ||
           test_machine_pwm() || test_machine_uart();
}
