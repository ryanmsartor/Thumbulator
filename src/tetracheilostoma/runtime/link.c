// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "link.h"
#include "module.h"

enum { TETRACHEILOSTOMA_LINK_MAX_PAYLOAD = 512 };

static const tetracheilostoma_config *active_config;

static bool linked(void)
{
    return active_config != NULL && active_config->link_send != NULL &&
           active_config->link_receive != NULL &&
           (active_config->link_connected == NULL ||
            active_config->link_connected(active_config->context));
}

static mp_obj_t link_init(void)
{
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(link_init_obj, link_init);

static mp_obj_t link_send(mp_obj_t data)
{
    mp_buffer_info_t buffer;
    mp_get_buffer_raise(data, &buffer, MP_BUFFER_READ);
    if (buffer.len > TETRACHEILOSTOMA_LINK_MAX_PAYLOAD)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("link message exceeds 512 bytes"));
    return mp_obj_new_bool(linked() &&
                           active_config->link_send(active_config->context,
                                                    buffer.buf, buffer.len));
}
static MP_DEFINE_CONST_FUN_OBJ_1(link_send_obj, link_send);

static mp_obj_t link_receive(void)
{
    uint8_t data[TETRACHEILOSTOMA_LINK_MAX_PAYLOAD];
    size_t length = 0;
    if (!linked() ||
        !active_config->link_receive(active_config->context, data, sizeof(data), &length))
        return mp_const_none;
    return mp_obj_new_bytes(data, length);
}
static MP_DEFINE_CONST_FUN_OBJ_0(link_receive_obj, link_receive);

void tetracheilostoma_link_register(const tetracheilostoma_config *config)
{
    qstr name = qstr_from_str("thumbyLink");
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t module = mp_obj_new_module(name);
    mp_obj_t link = mp_obj_new_module(qstr_from_str("_thumbulator_link"));
    active_config = config;
    tetracheilostoma_add_attribute(link, "initialized", mp_obj_new_bool(true));
    tetracheilostoma_add_attribute(link, "init", MP_OBJ_FROM_PTR(&link_init_obj));
    tetracheilostoma_add_attribute(link, "send", MP_OBJ_FROM_PTR(&link_send_obj));
    tetracheilostoma_add_attribute(link, "receive", MP_OBJ_FROM_PTR(&link_receive_obj));
    tetracheilostoma_add_attribute(module, "link", link);
    tetracheilostoma_add_attribute(thumby, "link", link);
}
