// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    static const char *const symbols[] = {
        "retro_set_environment", "retro_set_video_refresh", "retro_set_audio_sample",
        "retro_set_audio_sample_batch", "retro_set_input_poll", "retro_set_input_state",
        "retro_init", "retro_deinit", "retro_api_version", "retro_get_system_info",
        "retro_get_system_av_info", "retro_set_controller_port_device", "retro_reset",
        "retro_run", "retro_serialize_size", "retro_serialize", "retro_unserialize",
        "retro_cheat_reset", "retro_cheat_set", "retro_load_game", "retro_load_game_special",
        "retro_unload_game", "retro_get_region", "retro_get_memory_data", "retro_get_memory_size"
    };
    unsigned (RETRO_CALLCONV *version)(void);
    void (RETRO_CALLCONV *get_info)(struct retro_system_info *);
    struct retro_system_info info;
    void *handle, *symbol;
    size_t i;
    CHECK(argc == 2);
    handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(handle != NULL);
    for (i = 0; i < sizeof(symbols) / sizeof(symbols[0]); ++i)
        CHECK(dlsym(handle, symbols[i]) != NULL);
    CHECK(dlsym(handle, "mp_init") == NULL);
    CHECK(dlsym(handle, "tetracheilostoma_process_session_create") == NULL);
    CHECK(sizeof(symbol) == sizeof(version) && sizeof(symbol) == sizeof(get_info));
    symbol = dlsym(handle, "retro_api_version");
    memcpy(&version, &symbol, sizeof(version));
    symbol = dlsym(handle, "retro_get_system_info");
    memcpy(&get_info, &symbol, sizeof(get_info));
    CHECK(version() == RETRO_API_VERSION);
    get_info(&info);
    CHECK(strcmp(info.library_name, "Tetracheilostoma (Experimental)") == 0);
    CHECK(strcmp(info.library_version, TETRACHEILOSTOMA_TEST_VERSION) == 0);
    CHECK(strcmp(info.valid_extensions, "py") == 0 && !info.need_fullpath);
    CHECK(dlclose(handle) == 0);
    return 0;
}
