// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"
#include "framebuffer.h"

#include <stdio.h>

static retro_environment_t environment;
static retro_log_printf_t logger;

RETRO_API void retro_set_environment(retro_environment_t cb) { environment = cb; }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { (void)cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { (void)cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { (void)cb; }

RETRO_API void retro_init(void)
{
    struct retro_log_callback callback = { 0 };
    logger = NULL;
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &callback))
        logger = callback.log;
}

RETRO_API void retro_deinit(void) { logger = NULL; environment = NULL; }
RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_get_system_info(struct retro_system_info *info)
{
    if (info != NULL)
        *info = (struct retro_system_info){ "Thumbulator (Experimental)", "0.1", "uf2", false, true };
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
    if (info != NULL)
        *info = (struct retro_system_av_info){
            { THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH, THUMBY_HEIGHT, (float)THUMBY_WIDTH / THUMBY_HEIGHT },
            { 60.0, 48000.0 }
        };
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
    static const char message[] = "Thumbulator: firmware loading is not implemented";
    struct retro_message notice = { message, 300 };
    (void)game;
    if (logger != NULL) logger(RETRO_LOG_ERROR, "%s\n", message);
    else fprintf(stderr, "%s\n", message);
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_MESSAGE, &notice);
    return false;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }
RETRO_API void retro_reset(void) {}
RETRO_API void retro_run(void) {}
RETRO_API void retro_unload_game(void) {}
RETRO_API size_t retro_serialize_size(void) { return 0; }
RETRO_API bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
RETRO_API bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    (void)index; (void)enabled; (void)code;
}
RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t count)
{
    (void)type; (void)info; (void)count; return false;
}
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
