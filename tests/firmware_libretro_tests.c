// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static unsigned errors, messages;

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    (void)format;
    if (level == RETRO_LOG_ERROR) ++errors;
}

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_MESSAGE) {
        const struct retro_message *message = data;
        if (message->msg != NULL && message->frames != 0) ++messages;
        return true;
    }
    return false;
}

int main(void)
{
    struct retro_system_info info;
    struct retro_system_av_info av;
    uint8_t data = 0;
    struct retro_game_info game = { NULL, &data, sizeof(data), NULL };
    retro_set_environment(environment);
    retro_init();
    CHECK(retro_api_version() == RETRO_API_VERSION);
    retro_get_system_info(&info);
    CHECK(strcmp(info.library_name, "Thumbulator (Experimental)") == 0);
    CHECK(strcmp(info.valid_extensions, "uf2") == 0 && !info.need_fullpath);
    retro_get_system_av_info(&av);
    CHECK(av.geometry.base_width == 72 && av.geometry.base_height == 40);
    CHECK(!retro_load_game(&game) && errors == 1 && messages == 1);
    CHECK(retro_serialize_size() == 0);
    retro_unload_game();
    retro_deinit();
    return 0;
}
