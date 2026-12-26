// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "module.h"
#include "py/objarray.h"

typedef struct {
    mp_obj_base_t base;
    mp_obj_t owner;
    unsigned width;
} buffer_pointer;

static mp_obj_t pointer_subscr(mp_obj_t self, mp_obj_t index, mp_obj_t value)
{
    buffer_pointer *pointer = MP_OBJ_TO_PTR(self);
    mp_buffer_info_t buffer;
    if (value == MP_OBJ_NULL) return MP_OBJ_NULL;
    bool reading = value == MP_OBJ_SENTINEL;
    mp_get_buffer_raise(pointer->owner, &buffer, reading ? MP_BUFFER_READ : MP_BUFFER_WRITE);
    mp_int_t element = mp_obj_get_int(index);
    if (element < 0 || (size_t)element >= buffer.len / pointer->width)
        mp_raise_msg(&mp_type_IndexError, MP_ERROR_TEXT("pointer index out of range"));
    uint8_t *bytes = (uint8_t *)buffer.buf + (size_t)element * pointer->width;
    if (reading) {
        uint32_t result = bytes[0];
        for (unsigned i = 1; i < pointer->width; ++i)
            result |= (uint32_t)bytes[i] << (8 * i);
        return mp_obj_new_int_from_uint(result);
    }
    uint32_t bits = (uint32_t)mp_obj_get_int_truncated(value);
    for (unsigned i = 0; i < pointer->width; ++i)
        bytes[i] = (uint8_t)(bits >> (8 * i));
    return mp_const_none;
}

static mp_obj_type_t pointer_type = { .base = { &mp_type_type }, .subscr = pointer_subscr };

static mp_obj_t make_pointer(mp_obj_t owner, unsigned width)
{
    mp_buffer_info_t buffer;
    mp_get_buffer_raise(owner, &buffer, MP_BUFFER_READ);
    buffer_pointer *pointer = m_new_obj(buffer_pointer);
    pointer->base.type = &pointer_type;
    pointer->owner = owner;
    pointer->width = width;
    return MP_OBJ_FROM_PTR(pointer);
}

static mp_obj_t ptr8(mp_obj_t owner) { return make_pointer(owner, 1); }
static mp_obj_t ptr16(mp_obj_t owner) { return make_pointer(owner, 2); }
static mp_obj_t ptr32(mp_obj_t owner) { return make_pointer(owner, 4); }
static MP_DEFINE_CONST_FUN_OBJ_1(ptr8_obj, ptr8);
static MP_DEFINE_CONST_FUN_OBJ_1(ptr16_obj, ptr16);
static MP_DEFINE_CONST_FUN_OBJ_1(ptr32_obj, ptr32);

static mp_obj_t unavailable_thread(mp_obj_t function, mp_obj_t args)
{
    (void)function;
    (void)args;
    mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("worker threads unavailable"));
}
static MP_DEFINE_CONST_FUN_OBJ_2(unavailable_thread_obj, unavailable_thread);

void tetracheilostoma_viper_register(void)
{
    pointer_type.name = qstr_from_str("BufferPointer");
    mp_obj_t builtins = mp_obj_new_dict(3);
    MP_STATE_VM(mp_module_builtins_override_dict) = MP_OBJ_TO_PTR(builtins);
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr8")), MP_OBJ_FROM_PTR(&ptr8_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr16")), MP_OBJ_FROM_PTR(&ptr16_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr32")), MP_OBJ_FROM_PTR(&ptr32_obj));
    mp_obj_t thread = mp_obj_new_module(qstr_from_str("_thread"));
    tetracheilostoma_add_attribute(thread, "start_new_thread", MP_OBJ_FROM_PTR(&unavailable_thread_obj));
    mp_obj_new_module(qstr_from_str("emulator"));
}
