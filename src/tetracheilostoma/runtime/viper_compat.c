// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "module.h"
#include "guest_registers.h"
#include "viper_word.h"
#include "py/objarray.h"

typedef struct {
    mp_obj_base_t base;
    mp_obj_t owner;
    unsigned width;
    size_t offset;
    uint32_t register_address;
} buffer_pointer;

/* Guest addresses are handles into pinned Python buffers, never host pointers.
 * Registry lifetime is the MicroPython runtime; integer addresses can outlive
 * the temporary pointer object that created them. */
static mp_obj_t address_registry;
static uint32_t next_address;

static bool wide_elements(const mp_buffer_info_t *buffer)
{
    return (sizeof(long) == 8 && (buffer->typecode == 'l' || buffer->typecode == 'L')) ||
           (sizeof(void *) == 8 && buffer->typecode == 'P');
}

static size_t guest_length(const mp_buffer_info_t *buffer)
{
    return wide_elements(buffer) ? buffer->len / 2 : buffer->len;
}

static uint32_t address_for(mp_obj_t owner)
{
    size_t count;
    mp_obj_t *entries;
    mp_obj_list_get(address_registry, &count, &entries);
    for (size_t i = 0; i < count; ++i) {
        mp_obj_t *entry;
        mp_obj_get_array_fixed_n(entries[i], 3, &entry);
        if (entry[0] == owner) return (uint32_t)mp_obj_get_int(entry[1]);
    }
    mp_buffer_info_t buffer;
    mp_get_buffer_raise(owner, &buffer, MP_BUFFER_READ);
    size_t len = guest_length(&buffer);
    if (len > UINT32_C(0x10000000) || next_address > UINT32_C(0x3ffff000) - len)
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("pointer address space exhausted"));
    uint32_t base = next_address;
    next_address += (uint32_t)((len + 0x100f) & ~(size_t)0xfff);
    mp_obj_t entry[] = { owner, mp_obj_new_int_from_uint(base), mp_obj_new_int_from_uint(len) };
    mp_obj_list_append(address_registry, mp_obj_new_tuple(3, entry));
    return base;
}

static mp_obj_t pointer_unary(mp_unary_op_t op, mp_obj_t self)
{
    buffer_pointer *pointer = MP_OBJ_TO_PTR(self);
    if (op == MP_UNARY_OP_INT)
        return mp_obj_new_int_from_uint(pointer->register_address ? pointer->register_address :
                                        address_for(pointer->owner) + pointer->offset);
    return MP_OBJ_NULL;
}

static mp_obj_t pointer_subscr(mp_obj_t self, mp_obj_t index, mp_obj_t value)
{
    buffer_pointer *pointer = MP_OBJ_TO_PTR(self);
    mp_buffer_info_t buffer;
    if (value == MP_OBJ_NULL) return MP_OBJ_NULL;
    bool reading = value == MP_OBJ_SENTINEL;
    if (pointer->register_address) {
        uint32_t result;
        mp_int_t element = mp_obj_get_int(index);
        if (element < 0 || element >= 60 || !reading ||
            !tetracheilostoma_guest_read32(pointer->register_address + (uint32_t)element * 4, &result))
            mp_raise_msg(&mp_type_IndexError, MP_ERROR_TEXT("unsupported register access"));
        return mp_obj_new_int_from_uint(result);
    }
    mp_get_buffer_raise(pointer->owner, &buffer, reading ? MP_BUFFER_READ : MP_BUFFER_WRITE);
    size_t len = guest_length(&buffer);
    mp_int_t element = mp_obj_get_int(index);
    if (element < 0 || pointer->offset > len ||
        (size_t)element >= (len - pointer->offset) / pointer->width) {
        if (reading) return mp_obj_new_int_from_uint(0);
        mp_raise_msg(&mp_type_IndexError, MP_ERROR_TEXT("pointer index out of range"));
    }
    size_t offset = pointer->offset + (size_t)element * pointer->width;
    uint8_t *bytes = buffer.buf;
    bool wide = wide_elements(&buffer);
    uint32_t bits = reading ? 0 : (uint32_t)mp_obj_get_int_truncated(value);
    for (unsigned i = 0; i < pointer->width; ++i) {
        size_t logical = offset + i;
        size_t physical = wide ? (logical / 4) * 8 + logical % 4 : logical;
        if (reading) bits |= (uint32_t)bytes[physical] << (8 * i);
        else bytes[physical] = (uint8_t)(bits >> (8 * i));
    }
    if (reading) return mp_obj_new_int_from_uint(bits);
    if (wide) {
        for (size_t element_index = offset / 4; element_index <= (offset + pointer->width - 1) / 4; ++element_index) {
            size_t start = element_index * 8;
            uint8_t extension = buffer.typecode == 'l' && (bytes[start + 3] & 0x80) ? 0xff : 0;
            for (size_t i = 4; i < 8; ++i) bytes[start + i] = extension;
        }
    }
    return mp_const_none;
}

static mp_obj_type_t pointer_type = { .base = { &mp_type_type }, .unary_op = pointer_unary, .subscr = pointer_subscr };

static mp_obj_t make_pointer(mp_obj_t owner, unsigned width)
{
    size_t offset = 0;
    uint32_t register_address = 0;
    if (mp_obj_is_int(owner) && width == 4 &&
        tetracheilostoma_guest_pointer32((uint32_t)mp_obj_get_int_truncated(owner))) {
        register_address = (uint32_t)mp_obj_get_int_truncated(owner);
        owner = mp_const_none;
    } else if (mp_obj_is_int(owner)) {
        mp_uint_t address = mp_obj_get_int_truncated(owner);
        size_t count;
        mp_obj_t *entries;
        mp_obj_list_get(address_registry, &count, &entries);
        bool found = false;
        for (size_t i = 0; i < count; ++i) {
            mp_obj_t *entry;
            mp_obj_get_array_fixed_n(entries[i], 3, &entry);
            mp_uint_t base = mp_obj_get_int(entry[1]);
            mp_uint_t len = mp_obj_get_int(entry[2]);
            if (address >= base && address - base <= len) {
                owner = entry[0]; offset = address - base; found = true; break;
            }
        }
        if (!found) mp_raise_ValueError(MP_ERROR_TEXT("unknown pointer address"));
    } else if (mp_obj_is_type(owner, &pointer_type)) {
        buffer_pointer *other = MP_OBJ_TO_PTR(owner);
        offset = other->offset;
        register_address = other->register_address;
        if (register_address && width != 4)
            mp_raise_ValueError(MP_ERROR_TEXT("unsupported register width"));
        owner = other->owner;
    }
    mp_buffer_info_t buffer;
    if (!register_address) mp_get_buffer_raise(owner, &buffer, MP_BUFFER_READ);
    buffer_pointer *pointer = m_new_obj(buffer_pointer);
    pointer->base.type = &pointer_type;
    pointer->owner = owner;
    pointer->width = width;
    pointer->offset = offset;
    pointer->register_address = register_address;
    return MP_OBJ_FROM_PTR(pointer);
}

static mp_obj_t viper_uint(mp_obj_t value) { return mp_obj_new_int_from_uint((uint32_t)mp_obj_get_int_truncated(value)); }
static MP_DEFINE_CONST_FUN_OBJ_1(viper_uint_obj, viper_uint);

/* Internal primitives for typed source translation. Arguments are reduced to
 * guest words; the final argument selects the result's signed interpretation. */
static mp_obj_t viper_shift_result(uint32_t bits, bool is_unsigned)
{
    if (is_unsigned) return mp_obj_new_int_from_uint(bits);
    return mp_obj_new_int((mp_int_t)tetracheilostoma_viper_signed(bits));
}

static mp_obj_t viper_lshift(mp_obj_t value, mp_obj_t count, mp_obj_t unsigned_flag)
{
    uint32_t bits = tetracheilostoma_viper_lshift((uint32_t)mp_obj_get_int_truncated(value),
                                                   (uint32_t)mp_obj_get_int_truncated(count));
    return viper_shift_result(bits, mp_obj_is_true(unsigned_flag));
}

static mp_obj_t viper_rshift(mp_obj_t value, mp_obj_t count, mp_obj_t unsigned_flag)
{
    bool is_unsigned = mp_obj_is_true(unsigned_flag);
    uint32_t bits = tetracheilostoma_viper_rshift((uint32_t)mp_obj_get_int_truncated(value),
                                                   (uint32_t)mp_obj_get_int_truncated(count), is_unsigned);
    return viper_shift_result(bits, is_unsigned);
}
static MP_DEFINE_CONST_FUN_OBJ_3(viper_lshift_obj, viper_lshift);
static MP_DEFINE_CONST_FUN_OBJ_3(viper_rshift_obj, viper_rshift);

static mp_obj_t ptr(mp_obj_t owner) { return make_pointer(owner, 1); }
static mp_obj_t ptr8(mp_obj_t owner) { return make_pointer(owner, 1); }
static mp_obj_t ptr16(mp_obj_t owner) { return make_pointer(owner, 2); }
static mp_obj_t ptr32(mp_obj_t owner) { return make_pointer(owner, 4); }
static MP_DEFINE_CONST_FUN_OBJ_1(ptr_obj, ptr);
static MP_DEFINE_CONST_FUN_OBJ_1(ptr8_obj, ptr8);
static MP_DEFINE_CONST_FUN_OBJ_1(ptr16_obj, ptr16);
static MP_DEFINE_CONST_FUN_OBJ_1(ptr32_obj, ptr32);

void tetracheilostoma_viper_register(bool expose_emulator_module)
{
    pointer_type.name = qstr_from_str("BufferPointer");
    mp_obj_t builtins = mp_obj_new_dict(5);
    address_registry = mp_obj_new_list(0, NULL);
    next_address = UINT32_C(0x10000000);
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("_viper_address_registry")), address_registry);
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr")), MP_OBJ_FROM_PTR(&ptr_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("uint")), MP_OBJ_FROM_PTR(&viper_uint_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("_tetra_viper_lshift")), MP_OBJ_FROM_PTR(&viper_lshift_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("_tetra_viper_rshift")), MP_OBJ_FROM_PTR(&viper_rshift_obj));
    MP_STATE_VM(mp_module_builtins_override_dict) = MP_OBJ_TO_PTR(builtins);
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr8")), MP_OBJ_FROM_PTR(&ptr8_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr16")), MP_OBJ_FROM_PTR(&ptr16_obj));
    mp_obj_dict_store(builtins, MP_OBJ_NEW_QSTR(qstr_from_str("ptr32")), MP_OBJ_FROM_PTR(&ptr32_obj));
    if (expose_emulator_module) mp_obj_new_module(qstr_from_str("emulator"));
}
