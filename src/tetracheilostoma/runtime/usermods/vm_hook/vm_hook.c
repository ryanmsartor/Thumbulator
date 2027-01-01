// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vm_hook.h"
#include "py/runtime.h"
#include "py/bc0.h"
#include "py/objfun.h"
#include "../../random_compat.h"

static uint64_t random_state;

void tetracheilostoma_random_seed(uint64_t seed)
{
    random_state = seed == 0 ? UINT64_C(0x9e3779b97f4a7c15) : seed;
}

unsigned long tetracheilostoma_mp_random_seed(void)
{
    random_state ^= random_state >> 12;
    random_state ^= random_state << 25;
    random_state ^= random_state >> 27;
    return (unsigned long)((random_state * UINT64_C(2685821657736338717)) >>
                           (sizeof(unsigned long) == 8 ? 0 : 32));
}

#if defined(TETRACHEILOSTOMA_VM_PROFILE)
#include <stdio.h>
#include <stdlib.h>

static uint64_t profile_opcodes[256];
static uint64_t profile_calls[TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT];
static uint64_t profile_opcode_total;
enum { PROFILE_FUNCTION_SLOTS = 512 };
static struct {
    const mp_obj_fun_bc_t *function;
    uint64_t count;
} profile_functions[PROFILE_FUNCTION_SLOTS];

static void profile_function_add(const mp_obj_fun_bc_t *function)
{
    uintptr_t slot = ((uintptr_t)function >> 4) % PROFILE_FUNCTION_SLOTS;
    for (unsigned probe = 0; probe < PROFILE_FUNCTION_SLOTS; ++probe) {
        unsigned index = (unsigned)(slot + probe) % PROFILE_FUNCTION_SLOTS;
        if (profile_functions[index].function == function) {
            ++profile_functions[index].count;
            return;
        }
        if (profile_functions[index].function == NULL) {
            profile_functions[index].function = function;
            profile_functions[index].count = 1;
            return;
        }
    }
}

static const char *profile_function_name(const mp_obj_fun_bc_t *function)
{
    const byte *ip = function->bytecode;
    mp_uint_t block_name;
    MP_BC_PRELUDE_SIG_DECODE(ip);
    MP_BC_PRELUDE_SIZE_DECODE(ip);
    block_name = mp_decode_uint_value(ip);
    for (size_t i = 0; i < 1 + n_pos_args + n_kwonly_args; ++i) ip = mp_decode_uint_skip(ip);
    (void)ip;
    #if MICROPY_EMIT_BYTECODE_USES_QSTR_TABLE
    block_name = function->context->constants.qstr_table[block_name];
    #endif
    return qstr_str((qstr)block_name);
}

static const char *profile_opcode_name(unsigned opcode)
{
    if (opcode >= MP_BC_LOAD_CONST_SMALL_INT_MULTI &&
        opcode < MP_BC_LOAD_CONST_SMALL_INT_MULTI + MP_BC_LOAD_CONST_SMALL_INT_MULTI_NUM)
        return "LOAD_CONST_SMALL_INT_MULTI";
    if (opcode >= MP_BC_LOAD_FAST_MULTI && opcode < MP_BC_LOAD_FAST_MULTI + MP_BC_LOAD_FAST_MULTI_NUM)
        return "LOAD_FAST_MULTI";
    if (opcode >= MP_BC_STORE_FAST_MULTI && opcode < MP_BC_STORE_FAST_MULTI + MP_BC_STORE_FAST_MULTI_NUM)
        return "STORE_FAST_MULTI";
    if (opcode >= MP_BC_UNARY_OP_MULTI && opcode < MP_BC_UNARY_OP_MULTI + MP_BC_UNARY_OP_MULTI_NUM)
        return "UNARY_OP_MULTI";
    if (opcode >= MP_BC_BINARY_OP_MULTI && opcode < MP_BC_BINARY_OP_MULTI + MP_BC_BINARY_OP_MULTI_NUM)
        return "BINARY_OP_MULTI";
    switch (opcode) {
        case MP_BC_LOAD_CONST_FALSE: return "LOAD_CONST_FALSE";
        case MP_BC_LOAD_CONST_NONE: return "LOAD_CONST_NONE";
        case MP_BC_LOAD_CONST_TRUE: return "LOAD_CONST_TRUE";
        case MP_BC_LOAD_CONST_SMALL_INT: return "LOAD_CONST_SMALL_INT";
        case MP_BC_LOAD_CONST_STRING: return "LOAD_CONST_STRING";
        case MP_BC_LOAD_CONST_OBJ: return "LOAD_CONST_OBJ";
        case MP_BC_LOAD_NULL: return "LOAD_NULL";
        case MP_BC_LOAD_FAST_N: return "LOAD_FAST_N";
        case MP_BC_LOAD_DEREF: return "LOAD_DEREF";
        case MP_BC_LOAD_NAME: return "LOAD_NAME";
        case MP_BC_LOAD_GLOBAL: return "LOAD_GLOBAL";
        case MP_BC_LOAD_ATTR: return "LOAD_ATTR";
        case MP_BC_LOAD_METHOD: return "LOAD_METHOD";
        case MP_BC_LOAD_SUPER_METHOD: return "LOAD_SUPER_METHOD";
        case MP_BC_LOAD_BUILD_CLASS: return "LOAD_BUILD_CLASS";
        case MP_BC_LOAD_SUBSCR: return "LOAD_SUBSCR";
        case MP_BC_STORE_FAST_N: return "STORE_FAST_N";
        case MP_BC_STORE_DEREF: return "STORE_DEREF";
        case MP_BC_STORE_NAME: return "STORE_NAME";
        case MP_BC_STORE_GLOBAL: return "STORE_GLOBAL";
        case MP_BC_STORE_ATTR: return "STORE_ATTR";
        case MP_BC_STORE_SUBSCR: return "STORE_SUBSCR";
        case MP_BC_DELETE_FAST: return "DELETE_FAST";
        case MP_BC_DELETE_DEREF: return "DELETE_DEREF";
        case MP_BC_DELETE_NAME: return "DELETE_NAME";
        case MP_BC_DELETE_GLOBAL: return "DELETE_GLOBAL";
        case MP_BC_DUP_TOP: return "DUP_TOP";
        case MP_BC_DUP_TOP_TWO: return "DUP_TOP_TWO";
        case MP_BC_POP_TOP: return "POP_TOP";
        case MP_BC_ROT_TWO: return "ROT_TWO";
        case MP_BC_ROT_THREE: return "ROT_THREE";
        case MP_BC_UNWIND_JUMP: return "UNWIND_JUMP";
        case MP_BC_JUMP: return "JUMP";
        case MP_BC_POP_JUMP_IF_TRUE: return "POP_JUMP_IF_TRUE";
        case MP_BC_POP_JUMP_IF_FALSE: return "POP_JUMP_IF_FALSE";
        case MP_BC_JUMP_IF_TRUE_OR_POP: return "JUMP_IF_TRUE_OR_POP";
        case MP_BC_JUMP_IF_FALSE_OR_POP: return "JUMP_IF_FALSE_OR_POP";
        case MP_BC_SETUP_WITH: return "SETUP_WITH";
        case MP_BC_SETUP_EXCEPT: return "SETUP_EXCEPT";
        case MP_BC_SETUP_FINALLY: return "SETUP_FINALLY";
        case MP_BC_POP_EXCEPT_JUMP: return "POP_EXCEPT_JUMP";
        case MP_BC_FOR_ITER: return "FOR_ITER";
        case MP_BC_WITH_CLEANUP: return "WITH_CLEANUP";
        case MP_BC_END_FINALLY: return "END_FINALLY";
        case MP_BC_GET_ITER: return "GET_ITER";
        case MP_BC_GET_ITER_STACK: return "GET_ITER_STACK";
        case MP_BC_BUILD_TUPLE: return "BUILD_TUPLE";
        case MP_BC_BUILD_LIST: return "BUILD_LIST";
        case MP_BC_BUILD_MAP: return "BUILD_MAP";
        case MP_BC_STORE_MAP: return "STORE_MAP";
        case MP_BC_BUILD_SET: return "BUILD_SET";
        case MP_BC_BUILD_SLICE: return "BUILD_SLICE";
        case MP_BC_STORE_COMP: return "STORE_COMP";
        case MP_BC_UNPACK_SEQUENCE: return "UNPACK_SEQUENCE";
        case MP_BC_UNPACK_EX: return "UNPACK_EX";
        case MP_BC_RETURN_VALUE: return "RETURN_VALUE";
        case MP_BC_RAISE_LAST: return "RAISE_LAST";
        case MP_BC_RAISE_OBJ: return "RAISE_OBJ";
        case MP_BC_RAISE_FROM: return "RAISE_FROM";
        case MP_BC_YIELD_VALUE: return "YIELD_VALUE";
        case MP_BC_YIELD_FROM: return "YIELD_FROM";
        case MP_BC_MAKE_FUNCTION: return "MAKE_FUNCTION";
        case MP_BC_MAKE_FUNCTION_DEFARGS: return "MAKE_FUNCTION_DEFARGS";
        case MP_BC_MAKE_CLOSURE: return "MAKE_CLOSURE";
        case MP_BC_MAKE_CLOSURE_DEFARGS: return "MAKE_CLOSURE_DEFARGS";
        case MP_BC_CALL_FUNCTION: return "CALL_FUNCTION";
        case MP_BC_CALL_FUNCTION_VAR_KW: return "CALL_FUNCTION_VAR_KW";
        case MP_BC_CALL_METHOD: return "CALL_METHOD";
        case MP_BC_CALL_METHOD_VAR_KW: return "CALL_METHOD_VAR_KW";
        case MP_BC_IMPORT_NAME: return "IMPORT_NAME";
        case MP_BC_IMPORT_FROM: return "IMPORT_FROM";
        case MP_BC_IMPORT_STAR: return "IMPORT_STAR";
        default: return "OTHER";
    }
}

static const char *profile_call_name(unsigned call_id)
{
    static const char *const names[TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT] = {
        "mp_load_attr", "mp_load_method_maybe", "mp_binary_op", "mp_call_function_n_kw",
        "mp_call_method_n_kw", "mp_obj_subscr", "mp_map_lookup", "map_cache_hit", "map_cache_miss"
    };
    return call_id < TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT ? names[call_id] : "unknown";
}

void thumbulator_vm_profile_dump(void)
{
    const char *path = getenv("TETRACHEILOSTOMA_VM_PROFILE_PATH");
    FILE *file;
    if (path == NULL || path[0] == '\0') return;
    file = fopen(path, "w");
    if (file == NULL) return;
    fprintf(file, "total\t%llu\n", (unsigned long long)profile_opcode_total);
    for (unsigned opcode = 0; opcode < 256; ++opcode)
        if (profile_opcodes[opcode] != 0)
            fprintf(file, "opcode\t%s\t0x%02x\t%llu\n", profile_opcode_name(opcode), opcode,
                    (unsigned long long)profile_opcodes[opcode]);
    for (unsigned call_id = 0; call_id < TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT; ++call_id)
        fprintf(file, "call\t%s\t%llu\n", profile_call_name(call_id),
                (unsigned long long)profile_calls[call_id]);
    for (unsigned index = 0; index < PROFILE_FUNCTION_SLOTS; ++index)
        if (profile_functions[index].function != NULL)
            fprintf(file, "function\t%s\t%llu\n",
                    profile_function_name(profile_functions[index].function),
                    (unsigned long long)profile_functions[index].count);
    fclose(file);
}

void thumbulator_vm_profile_opcode(uint8_t opcode, const struct _mp_obj_fun_bc_t *function)
{
    ++profile_opcodes[opcode];
    ++profile_opcode_total;
    profile_function_add((const mp_obj_fun_bc_t *)function);
    if ((profile_opcode_total & UINT64_C(0x3fffff)) == 0) thumbulator_vm_profile_dump();
}

void thumbulator_vm_profile_call(unsigned call_id)
{
    if (call_id < TETRACHEILOSTOMA_VM_PROFILE_CALL_COUNT) ++profile_calls[call_id];
}
#endif

static thumbulator_vm_poll_fn active_poll;
static thumbulator_vm_timer_poll_fn active_timer_poll;
static void *active_context;
static bool interrupted;

void thumbulator_vm_set_poll(thumbulator_vm_poll_fn poll, void *context)
{
    active_poll = poll;
    active_context = context;
    interrupted = false;
}

void thumbulator_vm_set_timer_poll(thumbulator_vm_timer_poll_fn poll)
{
    active_timer_poll = poll;
}

bool thumbulator_vm_interrupted(void)
{
    return interrupted;
}

void thumbulator_vm_poll(void)
{
    if (active_timer_poll != NULL) active_timer_poll();
    if (active_poll != NULL && !active_poll(active_context)) {
        interrupted = true;
        mp_sched_keyboard_interrupt();
    }
}
