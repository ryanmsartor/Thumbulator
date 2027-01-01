// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "audio_state.h"
#include "process_bridge.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool first, second, third, sound, pressed = true;
static tetracheilostoma_libretro_process_bridge *link_bridge;
static bool link_sent;
static bool link_callback_error;
static uint8_t link_packet[516];
static size_t link_packet_length;
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 && id == RETRO_DEVICE_ID_JOYPAD_A && pressed;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    if (data == NULL || width != THUMBY_WIDTH || height != THUMBY_HEIGHT ||
        pitch != THUMBY_WIDTH * sizeof(*pixels)) return;
    if (pixels[0] == 0x00ffffff) first = true;
    if (pixels[1] == 0x00ffffff) second = true;
    if (pixels[2] == 0x00ffffff) third = true;
}
static size_t RETRO_CALLCONV output(const int16_t *samples, size_t frames)
{
    sound = frames == 4 && samples[0] == 8192 && samples[4] == -8192;
    return frames;
}
static size_t RETRO_CALLCONV partial(const int16_t *samples, size_t frames)
{
    sound = frames == 4 && samples[0] == 8192 && samples[4] == -8192;
    return 2;
}
static size_t RETRO_CALLCONV accept_remaining(const int16_t *samples, size_t frames)
{
    sound = frames == 2 && samples[0] == -8192 && samples[2] == -8192;
    return frames;
}

static void RETRO_CALLCONV netpacket_send(int flags, const void *data, size_t length,
                                          uint16_t client_id)
{
    static const uint8_t reply[] = { 0x54, 0x4c, 2, 0, 'i', 'n' };
    if (client_id != RETRO_NETPACKET_BROADCAST ||
        (flags & RETRO_NETPACKET_RELIABLE) == 0 || length > sizeof(link_packet)) {
        link_callback_error = true;
        return;
    }
    memcpy(link_packet, data, length);
    link_packet_length = length;
    link_sent = true;
    if (tetracheilostoma_libretro_process_bridge_link_receive(
            link_bridge, reply, sizeof(reply)) != 0)
        link_callback_error = true;
}

static int check_audio_state_edges(void)
{
    uint8_t state[THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE];
    thumbulator_libretro_audio audio, restored;
    thumby_tone tone, restored_tone;
    int16_t samples[26];
    size_t i;
    CHECK(thumby_tone_init(&tone, 48000) && thumby_tone_play(&tone, 440, 20));
    CHECK(thumby_tone_render(&tone, samples, 13, 26));
    CHECK(thumbulator_libretro_audio_init(&audio, 48000));
    CHECK(thumby_tone_play(&audio.mixer.tone, 123, 10));
    audio.offset = 1;
    audio.count = THUMBULATOR_LIBRETRO_AUDIO_CAPACITY - 1;
    for (i = 0; i < audio.count * 2; ++i)
        audio.samples[2 + i] = i % 2 == 0 ? INT16_MIN : INT16_MAX;
    CHECK(tetracheilostoma_libretro_audio_state_save(&tone, &audio, state, sizeof(state)));
    CHECK(thumby_tone_init(&restored_tone, 48000) && thumbulator_libretro_audio_init(&restored, 48000));
    CHECK(tetracheilostoma_libretro_audio_state_load(&restored_tone, &restored, state, sizeof(state)));
    CHECK(restored_tone.phase == tone.phase && restored_tone.remaining == tone.remaining &&
          restored_tone.frequency == tone.frequency && restored.mixer.tone.frequency == 123 &&
          restored.offset == 0 && restored.count == audio.count);
    for (i = 0; i < restored.count * 2; ++i)
        CHECK(restored.samples[i] == audio.samples[2 + i]);
    CHECK(thumby_tone_init(&restored_tone, 44100));
    CHECK(!tetracheilostoma_libretro_audio_state_load(&restored_tone, &restored, state, sizeof(state)));
    CHECK(restored_tone.sample_rate == 44100 && restored.count == audio.count &&
          restored.samples[0] == INT16_MIN);
    state[16] = 0xff;
    state[17] = 0xff;
    state[18] = 0xff;
    state[19] = 0xff;
    CHECK(thumby_tone_init(&restored_tone, 48000));
    CHECK(!tetracheilostoma_libretro_audio_state_load(&restored_tone, &restored, state, sizeof(state)));
    CHECK(restored_tone.frequency == 0 && restored.count == audio.count && restored.samples[0] == INT16_MIN);
    audio.offset = 0;
    audio.count = THUMBULATOR_LIBRETRO_AUDIO_CAPACITY;
    audio.samples[0] = INT16_MAX;
    audio.samples[1] = INT16_MIN;
    CHECK(tetracheilostoma_libretro_audio_state_save(&tone, &audio, state, sizeof(state)));
    CHECK(tetracheilostoma_libretro_audio_state_load(&restored_tone, &restored, state, sizeof(state)));
    CHECK(restored.count == THUMBULATOR_LIBRETRO_AUDIO_CAPACITY && restored.samples[0] == INT16_MAX &&
          restored.samples[1] == INT16_MIN && restored.samples[restored.count * 2 - 1] == INT16_MAX);
    audio.count = 0;
    CHECK(tetracheilostoma_libretro_audio_state_save(&tone, &audio, state, sizeof(state)));
    CHECK(tetracheilostoma_libretro_audio_state_load(&restored_tone, &restored, state, sizeof(state)));
    CHECK(restored.count == 0 && restored.offset == 0);
    audio.offset = THUMBULATOR_LIBRETRO_AUDIO_CAPACITY;
    audio.count = 1;
    CHECK(!tetracheilostoma_libretro_audio_state_save(&tone, &audio, state, sizeof(state)));
    CHECK(state[0] == 'T' && state[56] == 0);
    return 0;
}

static int check_release_without_frame(const char *worker)
{
    static const char source[] =
        "import thumby\n"
        "while not thumby.buttonA.pressed(): thumby.display.update()\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n"
        "while thumby.buttonA.pressed(): pass\n"
        "thumby.display.setPixel(1, 0, 1)\n"
        "thumby.display.update()\n"
        "while not thumby.buttonA.pressed(): pass\n"
        "thumby.display.setPixel(2, 0, 1)\n"
        "thumby.display.update()\n";
    tetracheilostoma_process_start start = { "button_loop.py", source, sizeof(source) - 1, NULL, 0 };
    tetracheilostoma_process_session *session;
    tetracheilostoma_libretro_process_bridge bridge;
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    int status;
    unsigned i;
    first = second = third = false;
    pressed = false;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    CHECK(tetracheilostoma_libretro_process_bridge_init(&bridge, session, 1000));
    for (i = 0; i < 50; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        nanosleep(&delay, NULL);
    }

    pressed = true;
    for (i = 0; i < 3000 && !first; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first && !second);
    for (i = 0; i < 50; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        CHECK(!second);
        nanosleep(&delay, NULL);
    }
    pressed = false;
    for (i = 0; i < 3000 && !second; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!second) nanosleep(&delay, NULL);
    }
    CHECK(second);
    for (i = 0; i < 50; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        CHECK(!third);
        nanosleep(&delay, NULL);
    }
    pressed = true;
    for (i = 0; i < 3000 && !third; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!third) nanosleep(&delay, NULL);
    }
    CHECK(third);
    CHECK(tetracheilostoma_libretro_process_bridge_stop(&bridge) == 0);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && tetracheilostoma_process_session_close(session) == 0);
    return 0;
}

static int check_link_bridge(const char *worker)
{
    static const char source[] =
        "import thumby\n"
        "assert thumby.link.send(b'out')\n"
        "while thumby.link.receive() != b'in': pass\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n";
    tetracheilostoma_process_start start = {
        .name = "link.py", .source = source, .source_length = sizeof(source) - 1,
        .link_connected = true
    };
    tetracheilostoma_process_session *session;
    tetracheilostoma_libretro_process_bridge bridge;
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    int status;
    first = link_sent = link_callback_error = false;
    link_packet_length = 0;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    CHECK(tetracheilostoma_libretro_process_bridge_init(&bridge, session, 1000));
    link_bridge = &bridge;
    tetracheilostoma_libretro_process_bridge_link_start(&bridge, true, netpacket_send);
    for (unsigned i = 0; i < 3000 && !first; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(
                  &bridge, poll_input, input_state, video) == 0);
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first && link_sent && !link_callback_error && link_packet_length == 7);
    CHECK(link_packet[0] == 0x54 && link_packet[1] == 0x4c &&
          link_packet[2] == 3 && link_packet[3] == 0 &&
          memcmp(link_packet + 4, "out", 3) == 0);
    CHECK(tetracheilostoma_libretro_process_bridge_stop(&bridge) == 0);
    for (unsigned i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && tetracheilostoma_process_session_close(session) == 0);
    link_bridge = NULL;
    return 0;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby\n"
        "thumby.audio.play(250, 12)\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n"
        "if thumby.buttonA.pressed():\n"
        "    thumby.display.setPixel(0, 0, 0)\n"
        "    thumby.display.setPixel(1, 0, 1)\n"
        "    thumby.display.update()\n";
    tetracheilostoma_process_start start = { "bridge.py", source, sizeof(source) - 1, NULL, 0 };
    tetracheilostoma_process_session *session;
    tetracheilostoma_libretro_process_bridge bridge;
    uint8_t audio_state[THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE];
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    int status;
    unsigned i;
    CHECK(argc == 2);
    CHECK(check_audio_state_edges() == 0);
    CHECK(tetracheilostoma_process_session_create(argv[1], &start, &session) == 0);
    CHECK(tetracheilostoma_libretro_process_bridge_init(&bridge, session, 1000));
    for (i = 0; i < 3000 && !first; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first);
    CHECK(tetracheilostoma_libretro_process_bridge_audio(&bridge, partial, 4) ==
          THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE && sound);
    CHECK(tetracheilostoma_libretro_process_bridge_audio(&bridge, output, 4) == THUMBULATOR_LIBRETRO_AUDIO_PENDING);
    CHECK(tetracheilostoma_libretro_audio_state_save(&bridge.tone, &bridge.audio, audio_state, sizeof(audio_state)));
    CHECK(!tetracheilostoma_libretro_audio_state_load(&bridge.tone, &bridge.audio, audio_state, sizeof(audio_state) - 1));
    audio_state[4] = 2;
    CHECK(!tetracheilostoma_libretro_audio_state_load(&bridge.tone, &bridge.audio, audio_state, sizeof(audio_state)));
    CHECK(bridge.audio.offset == 2 && bridge.audio.count == 2 && bridge.tone.remaining == 8);
    audio_state[4] = 1;
    audio_state[56] = 0xff;
    audio_state[57] = 0xff;
    CHECK(!tetracheilostoma_libretro_audio_state_load(&bridge.tone, &bridge.audio, audio_state, sizeof(audio_state)));
    CHECK(bridge.audio.offset == 2 && bridge.audio.count == 2 && bridge.tone.remaining == 8);
    audio_state[56] = 2;
    audio_state[57] = 0;
    CHECK(thumbulator_libretro_audio_flush(&bridge.audio, accept_remaining) == THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    CHECK(tetracheilostoma_libretro_process_bridge_audio(&bridge, output, 4) == THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    CHECK(bridge.tone.remaining == 4);
    CHECK(tetracheilostoma_libretro_audio_state_load(&bridge.tone, &bridge.audio, audio_state, sizeof(audio_state)));
    CHECK(bridge.audio.offset == 0 && bridge.audio.count == 2 && bridge.tone.remaining == 8);
    CHECK(thumbulator_libretro_audio_flush(&bridge.audio, accept_remaining) == THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    CHECK(tetracheilostoma_libretro_process_bridge_audio(&bridge, output, 4) == THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    for (i = 0; i < 3000 && !second; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!second) nanosleep(&delay, NULL);
    }
    CHECK(second);
    CHECK(tetracheilostoma_libretro_process_bridge_stop(&bridge) == 0);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && tetracheilostoma_process_session_close(session) == 0);
    CHECK(check_release_without_frame(argv[1]) == 0);
    CHECK(check_link_bridge(argv[1]) == 0);
    return 0;
}
