// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "session.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int wait_for(tetracheilostoma_session *session, tetracheilostoma_session_state expected,
                    tetracheilostoma_status *result)
{
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    for (i = 0; i < 3000; ++i) {
        tetracheilostoma_session_state state;
        if (tetracheilostoma_session_state_get(session, &state, result) != TETRACHEILOSTOMA_SESSION_OK) return 1;
        if (state == expected) return 0;
        if (state == TETRACHEILOSTOMA_SESSION_FINISHED) return 1;
        nanosleep(&delay, NULL);
    }
    return 1;
}

int main(void)
{
    static const char slow_source[] =
        "import thumby\n"
        "thumby.display.setFPS(0.1)\n"
        "thumby.display.update()\n"
        "thumby.display.update()\n"
        "raise AssertionError('stop did not interrupt frame wait')\n";
    static const char text_source[] =
        "import thumby\n"
        "thumby.display.fill(0)\n"
        "thumby.display.drawText('!', 0, 0, 1)\n"
        "thumby.display.update()\n";
    uint8_t font[] = { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
    uint8_t mapped_font[] = { 0, 0, 1, 2 };
    char mapped_path[] = "/lib/custom.bin";
    tetracheilostoma_font fonts[] = { { mapped_path, mapped_font, sizeof(mapped_font) } };
    static const char mapped_source[] =
        "import thumby\n"
        "thumby.display.setFont('/lib/custom.bin', 2, 2, 1)\n"
        "thumby.display.fill(0)\n"
        "thumby.display.drawText('!', 0, 0, 1)\n"
        "thumby.display.update()\n";
    char source[] =
        "import thumby\n"
        "x = 0\n"
        "while True:\n"
        "    if thumby.buttonR.pressed(): x += 1\n"
        "    thumby.display.fill(0)\n"
        "    thumby.display.setPixel(x, 0, 1)\n"
        "    thumby.display.update()\n";
    tetracheilostoma_session *session;
    tetracheilostoma_session *other;
    tetracheilostoma_status result;
    thumby_framebuffer frame;
    int color;

    {
        static const char audio_source[] =
            "import thumby\n"
            "thumby.audio.play(440, 25)\n"
            "thumby.audio.play(880, 10)\n"
            "thumby.audio.stop()\n"
            "thumby.audio.playBlocking(220, 5)\n";
        tetracheilostoma_session_tone tone;
        bool available;
        CHECK(tetracheilostoma_session_create("audio.py", audio_source, sizeof(audio_source) - 1, &session) ==
              TETRACHEILOSTOMA_SESSION_OK);
        CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
        CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
        CHECK(result == TETRACHEILOSTOMA_OK);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && available);
        CHECK(!tone.stop && tone.frequency_hz == 440 && tone.duration_ms == 25);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && available);
        CHECK(!tone.stop && tone.frequency_hz == 880 && tone.duration_ms == 10);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && available);
        CHECK(tone.stop);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && available);
        CHECK(!tone.stop && tone.frequency_hz == 220 && tone.duration_ms == 5);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && available);
        CHECK(tone.stop);
        CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && !available);
        CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
        {
            static const char blocking_source[] = "import thumby\nthumby.audio.playBlocking(440, 10000)\n";
            const struct timespec delay = { 0, 1000000 };
            unsigned i;
            CHECK(tetracheilostoma_session_create("blocking.py", blocking_source, sizeof(blocking_source) - 1,
                                             &session) == TETRACHEILOSTOMA_SESSION_OK);
            CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
            available = false;
            for (i = 0; i < 3000 && !available; ++i) {
                CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK);
                if (!available) nanosleep(&delay, NULL);
            }
            CHECK(available && !tone.stop);
            CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
            CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
            CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
            CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
        }
        {
            static const char overflow_source[] =
                "import thumby\n"
                "for i in range(257): thumby.audio.play(440, 1)\n";
            unsigned i;
            CHECK(tetracheilostoma_session_create("overflow.py", overflow_source, sizeof(overflow_source) - 1,
                                             &session) == TETRACHEILOSTOMA_SESSION_OK);
            CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
            CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
            CHECK(result == TETRACHEILOSTOMA_EXCEPTION);
            for (i = 0; i < 256; ++i)
                CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK &&
                      available && tone.frequency_hz == 440);
            CHECK(tetracheilostoma_session_take_tone(session, &tone, &available) == TETRACHEILOSTOMA_SESSION_OK && !available);
            CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
        }
    }
    CHECK(tetracheilostoma_session_create("game.py", source, strlen(source), &session) == TETRACHEILOSTOMA_SESSION_OK);
    other = session;
    CHECK(tetracheilostoma_session_create(NULL, source, strlen(source), &other) ==
          TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT && other == NULL);
    source[0] = '!';
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_WRONG_STATE);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_WRONG_STATE);
    CHECK(tetracheilostoma_session_resume(session, 1u << 10) == TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_create("other.py", "x=1", 3, &other) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(other, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(other, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_BUSY);
    CHECK(tetracheilostoma_session_destroy(other) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_WRONG_STATE);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 0, &color) && color == 1);
    CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_RIGHT) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 1, 0, &color) && color == 1);
    CHECK(thumby_framebuffer_get(&frame, 0, 0, &color) && color == 0);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_create("stopped.py", "x=1", 3, &session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);

    CHECK(tetracheilostoma_session_create("done.py", "x=1", 3, &session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    {
        static const char freq_source[] =
            "import machine\n"
            "assert machine.freq() == 125000000\n"
            "assert machine.freq(125000000) is None\n"
            "assert machine.freq(48000000) is None\n"
            "assert machine.freq() == 48000000\n"
            "assert machine.freq(125000000) is None\n"
            "try:\n"
            "    machine.freq(123456789)\n"
            "except ValueError:\n"
            "    pass\n"
            "else:\n"
            "    assert False\n";
        CHECK(tetracheilostoma_session_create("freq.py", freq_source, sizeof(freq_source) - 1, &session) ==
              TETRACHEILOSTOMA_SESSION_OK);
        CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
        CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
        CHECK(result == TETRACHEILOSTOMA_OK);
        CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    }
    CHECK(tetracheilostoma_session_create_with_font("text.py", text_source, sizeof(text_source) - 1,
                                              font, sizeof(font) - 1, &session) ==
          TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT);
    CHECK(tetracheilostoma_session_create_with_font("text.py", text_source, sizeof(text_source) - 1,
                                              font, sizeof(font), &session) == TETRACHEILOSTOMA_SESSION_OK);
    font[5] = 0;
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 0, &color) && color == 1);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_create("slow.py", slow_source, sizeof(slow_source) - 1, &session) ==
          TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    {
        const struct timespec delay = { 0, 20000000 };
        tetracheilostoma_session_state state;
        nanosleep(&delay, NULL);
        CHECK(tetracheilostoma_session_state_get(session, &state, &result) == TETRACHEILOSTOMA_SESSION_OK);
        CHECK(state == TETRACHEILOSTOMA_SESSION_RUNNING);
    }
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_create_with_fonts("mapped.py", mapped_source, sizeof(mapped_source) - 1,
                                               NULL, 0, fonts, 1, &session) == TETRACHEILOSTOMA_SESSION_OK);
    mapped_font[2] = 0;
    mapped_path[0] = 'x';
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 0, &color) && color == 1);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    {
        tetracheilostoma_font duplicates[] = { fonts[0], fonts[0] };
        CHECK(tetracheilostoma_session_create_with_fonts("bad.py", "", 0, NULL, 0, duplicates, 2, &session) ==
              TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT);
    }
    return 0;
}
