// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine_compat.h"
#include "buttons.h"
#include "guest_registers.h"
#include "pin_compat.h"
#include "module.h"
#include "py/obj.h"

#include "py/objstr.h"
#include "py/runtime.h"

#include <pthread.h>
#include <string.h>
#include <time.h>

typedef struct {
    mp_obj_base_t base;
    mp_obj_t id;
    mp_obj_t mode;
    mp_obj_t pull;
    bool value;
} tetracheilostoma_pin;

typedef struct {
    mp_obj_base_t base;
    mp_int_t id;
} tetracheilostoma_spi;

typedef struct {
    mp_obj_base_t base;
    mp_int_t id;
} tetracheilostoma_uart;

typedef struct {
    mp_obj_base_t base;
    mp_int_t pin;
} tetracheilostoma_adc;

typedef struct {
    mp_obj_base_t base;
    mp_int_t pin;
    uint32_t frequency;
    uint16_t duty;
    bool active;
    bool raw_pwm_registers;
} tetracheilostoma_pwm;

typedef struct {
    mp_obj_base_t base;
    mp_int_t id;
    uint64_t deadline_ns;
    uint64_t period_ns;
    mp_obj_t callback;
    bool periodic;
    bool active;
} tetracheilostoma_timer;

typedef struct {
    mp_obj_base_t base;
    uint8_t element_size;
} tetracheilostoma_mem;

enum { TIMER_MAX_INSTANCES = 32, TIMER_ONE_SHOT = 0, TIMER_PERIODIC = 1 };

static mp_obj_type_t pin_type = { { &mp_type_type } };
static mp_obj_type_t spi_type = { { &mp_type_type } };
static mp_obj_type_t uart_type = { { &mp_type_type } };
static mp_obj_type_t adc_type = { { &mp_type_type } };
static mp_obj_type_t pwm_type = { { &mp_type_type } };
static mp_obj_type_t timer_type = { { &mp_type_type } };
static mp_obj_type_t machine_mem_type = { { &mp_type_type } };
static tetracheilostoma_mem machine_mem8 = { { &machine_mem_type }, 1 };
static tetracheilostoma_mem machine_mem16 = { { &machine_mem_type }, 2 };
static tetracheilostoma_mem machine_mem32 = { { &machine_mem_type }, 4 };
static tetracheilostoma_timer *timers[TIMER_MAX_INSTANCES];
static size_t timer_count;
static const tetracheilostoma_config *active_config;
static mp_obj_t platform_idle;
static pthread_t timer_owner;
static bool timer_polling;
static tetracheilostoma_pwm_play_fn pwm_play;
static tetracheilostoma_pwm_stop_fn pwm_stop;
static tetracheilostoma_machine_pwm_sample_fn pwm_sample;
static void *pwm_context;
static bool pwm_tone_started;
static uint32_t pwm_tone_frequency;
static tetracheilostoma_pwm *pwm_pin28;
static uint32_t pwm_slice6_divider;
static uint32_t pwm_slice6_top;
static uint32_t sio_gpio_out;

bool tetracheilostoma_machine_pin_id(mp_obj_t object, uint32_t *number)
{
    if (!mp_obj_is_type(object, &pin_type) || number == NULL) return false;
    mp_int_t id = mp_obj_get_int(((tetracheilostoma_pin *)MP_OBJ_TO_PTR(object))->id);
    if (id < 0 || id >= 30) return false;
    *number = (uint32_t)id;
    return true;
}

static mp_obj_t pin_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("id"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("mode"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("pull"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("value"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    tetracheilostoma_pin *pin = mp_obj_malloc(tetracheilostoma_pin, type);
    bool value = false;
    if (values[3].u_obj != mp_const_none) {
        value = mp_obj_is_true(values[3].u_obj);
    } else if (values[2].u_obj != mp_const_none && mp_obj_get_int(values[2].u_obj) == 1) {
        /* RP2 Pin.PULL_UP reads high until a host button drives it low. */
        value = true;
    }
    pin->id = values[0].u_obj;
    pin->mode = values[1].u_obj;
    pin->pull = values[2].u_obj;
    pin->value = value;
    return MP_OBJ_FROM_PTR(pin);
}

static mp_obj_t pin_init(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("mode"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("pull"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("value"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    tetracheilostoma_pin *pin = MP_OBJ_TO_PTR(args[0]);
    mp_arg_parse_all(n_args - 1, args + 1, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    if (values[0].u_obj != mp_const_none) pin->mode = values[0].u_obj;
    if (values[1].u_obj != mp_const_none) pin->pull = values[1].u_obj;
    if (values[2].u_obj != mp_const_none) pin->value = mp_obj_is_true(values[2].u_obj);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pin_init_obj, 1, pin_init);

static mp_obj_t pin_call(mp_obj_t self, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    tetracheilostoma_pin *pin = MP_OBJ_TO_PTR(self);
    mp_arg_check_num(n_args, n_kw, 0, 1, false);
    if (n_args) {
        pin->value = mp_obj_is_true(args[0]);
        return mp_const_none;
    }
    bool level;
    uint32_t number;
    if (pin->mode != mp_const_none && mp_obj_get_int(pin->mode) == 0 &&
        tetracheilostoma_machine_pin_id(self, &number) &&
        tetracheilostoma_buttons_pin_level(number, &level))
        return MP_OBJ_NEW_SMALL_INT(level);
    return MP_OBJ_NEW_SMALL_INT(pin->value);
}
static mp_obj_t pin_value(size_t n_args, const mp_obj_t *args)
{
    return pin_call(args[0], n_args - 1, 0, args + 1);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(pin_value_obj, 1, 2, pin_value);

static mp_obj_t pin_on(mp_obj_t self)
{
    ((tetracheilostoma_pin *)MP_OBJ_TO_PTR(self))->value = true;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(pin_on_obj, pin_on);

static mp_obj_t pin_off(mp_obj_t self)
{
    ((tetracheilostoma_pin *)MP_OBJ_TO_PTR(self))->value = false;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(pin_off_obj, pin_off);

static mp_obj_t pin_toggle(mp_obj_t self)
{
    tetracheilostoma_pin *pin = MP_OBJ_TO_PTR(self);
    pin->value = !pin->value;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(pin_toggle_obj, pin_toggle);

static mp_obj_t spi_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("id"), MP_ARG_OBJ, { .u_obj = MP_OBJ_NEW_SMALL_INT(0) } },
        { qstr_from_str("baudrate"), MP_ARG_INT, { .u_int = 100000 } },
        { qstr_from_str("polarity"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("phase"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("bits"), MP_ARG_INT, { .u_int = 8 } },
        { qstr_from_str("firstbit"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("sck"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("mosi"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("miso"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    tetracheilostoma_spi *spi = mp_obj_malloc(tetracheilostoma_spi, type);
    spi->id = mp_obj_get_int(values[0].u_obj);
    return MP_OBJ_FROM_PTR(spi);
}

static mp_obj_t spi_init(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("baudrate"), MP_ARG_INT, { .u_int = 100000 } },
        { qstr_from_str("polarity"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("phase"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("bits"), MP_ARG_INT, { .u_int = 8 } },
        { qstr_from_str("firstbit"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("sck"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("mosi"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("miso"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    (void)args[0];
    mp_arg_parse_all(n_args - 1, args + 1, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(spi_init_obj, 1, spi_init);

static mp_obj_t spi_deinit(mp_obj_t self)
{
    (void)self;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(spi_deinit_obj, spi_deinit);

static mp_obj_t spi_write(mp_obj_t self, mp_obj_t data)
{
    mp_buffer_info_t buffer;
    (void)self;
    mp_get_buffer_raise(data, &buffer, MP_BUFFER_READ);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(spi_write_obj, spi_write);

static mp_obj_t spi_read(size_t n_args, const mp_obj_t *args)
{
    size_t count = mp_obj_get_int(args[1]);
    byte fill = n_args == 3 ? (byte)mp_obj_get_int(args[2]) : 0;
    byte *buffer = m_new(byte, count);
    memset(buffer, fill, count);
    mp_obj_t result = mp_obj_new_bytes(buffer, count);
    m_del(byte, buffer, count);
    return result;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(spi_read_obj, 2, 3, spi_read);

static mp_obj_t spi_readinto(size_t n_args, const mp_obj_t *args)
{
    mp_buffer_info_t buffer;
    byte fill = n_args == 3 ? (byte)mp_obj_get_int(args[2]) : 0;
    mp_get_buffer_raise(args[1], &buffer, MP_BUFFER_WRITE);
    memset(buffer.buf, fill, buffer.len);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(spi_readinto_obj, 2, 3, spi_readinto);

static mp_obj_t spi_write_readinto(mp_obj_t self, mp_obj_t write_buffer, mp_obj_t read_buffer)
{
    mp_buffer_info_t buffer;
    (void)self;
    (void)write_buffer;
    mp_get_buffer_raise(read_buffer, &buffer, MP_BUFFER_WRITE);
    memset(buffer.buf, 0, buffer.len);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(spi_write_readinto_obj, spi_write_readinto);

static void uart_validate(const mp_arg_val_t *values, bool has_id)
{
    size_t offset = has_id ? 1 : 0;
    mp_int_t baudrate = values[offset].u_int;
    mp_int_t bits = values[offset + 1].u_int;
    mp_obj_t parity = values[offset + 2].u_obj;
    mp_int_t stop = values[offset + 3].u_int;
    if (baudrate <= 0 || (bits != 7 && bits != 8 && bits != 9) ||
        (stop != 1 && stop != 2) || values[offset + 6].u_int < 0 ||
        values[offset + 7].u_int < 0 || values[offset + 8].u_int < 0 ||
        values[offset + 9].u_int < 0 || values[offset + 10].u_int < 0 ||
        values[offset + 11].u_int < 0)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid UART configuration"));
    if (parity != mp_const_none) {
        mp_int_t parity_value = mp_obj_get_int(parity);
        if (parity_value != 0 && parity_value != 1)
            mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("UART parity must be 0, 1 or None"));
    }
}

static mp_obj_t uart_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("id"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("baudrate"), MP_ARG_INT, { .u_int = 9600 } },
        { qstr_from_str("bits"), MP_ARG_INT, { .u_int = 8 } },
        { qstr_from_str("parity"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("stop"), MP_ARG_INT, { .u_int = 1 } },
        { qstr_from_str("tx"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("rx"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("txbuf"), MP_ARG_INT, { .u_int = 256 } },
        { qstr_from_str("rxbuf"), MP_ARG_INT, { .u_int = 256 } },
        { qstr_from_str("timeout"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("timeout_char"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("invert"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("flow"), MP_ARG_INT, { .u_int = 0 } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    uart_validate(values, true);
    tetracheilostoma_uart *uart = mp_obj_malloc(tetracheilostoma_uart, type);
    uart->id = mp_obj_get_int(values[0].u_obj);
    return MP_OBJ_FROM_PTR(uart);
}

static mp_obj_t uart_init(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("baudrate"), MP_ARG_INT, { .u_int = 9600 } },
        { qstr_from_str("bits"), MP_ARG_INT, { .u_int = 8 } },
        { qstr_from_str("parity"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("stop"), MP_ARG_INT, { .u_int = 1 } },
        { qstr_from_str("tx"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("rx"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("txbuf"), MP_ARG_INT, { .u_int = 256 } },
        { qstr_from_str("rxbuf"), MP_ARG_INT, { .u_int = 256 } },
        { qstr_from_str("timeout"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("timeout_char"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("invert"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("flow"), MP_ARG_INT, { .u_int = 0 } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    (void)MP_OBJ_TO_PTR(args[0]);
    mp_arg_parse_all(n_args - 1, args + 1, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    uart_validate(values, false);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(uart_init_obj, 1, uart_init);

static mp_obj_t uart_any(mp_obj_t self)
{
    (void)self;
    return MP_OBJ_NEW_SMALL_INT(0);
}
static MP_DEFINE_CONST_FUN_OBJ_1(uart_any_obj, uart_any);

static mp_obj_t uart_read(size_t n_args, const mp_obj_t *args)
{
    if (n_args == 2 && mp_obj_get_int(args[1]) < -1)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid UART read size"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(uart_read_obj, 1, 2, uart_read);

static mp_obj_t uart_readinto(size_t n_args, const mp_obj_t *args)
{
    mp_buffer_info_t buffer;
    mp_int_t size;
    mp_get_buffer_raise(args[1], &buffer, MP_BUFFER_WRITE);
    size = n_args == 3 ? mp_obj_get_int(args[2]) : (mp_int_t)buffer.len;
    if (size < 0 || (size_t)size > buffer.len)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid UART readinto size"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(uart_readinto_obj, 2, 3, uart_readinto);

static mp_obj_t uart_write(mp_obj_t self, mp_obj_t data)
{
    mp_buffer_info_t buffer;
    (void)self;
    mp_get_buffer_raise(data, &buffer, MP_BUFFER_READ);
    return mp_obj_new_int_from_uint(buffer.len);
}
static MP_DEFINE_CONST_FUN_OBJ_2(uart_write_obj, uart_write);

static mp_obj_t uart_txdone(mp_obj_t self)
{
    (void)self;
    return mp_const_true;
}
static MP_DEFINE_CONST_FUN_OBJ_1(uart_txdone_obj, uart_txdone);

static mp_obj_t uart_flush(mp_obj_t self)
{
    (void)self;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(uart_flush_obj, uart_flush);

static mp_obj_t uart_deinit(mp_obj_t self)
{
    (void)self;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(uart_deinit_obj, uart_deinit);

static mp_obj_t adc_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("id"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    mp_int_t pin = mp_obj_is_type(values[0].u_obj, &pin_type) ?
                   mp_obj_get_int(((tetracheilostoma_pin *)MP_OBJ_TO_PTR(values[0].u_obj))->id) :
                   mp_obj_get_int(values[0].u_obj);
    if (pin < 26 || pin > 29)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("ADC pin must be 26, 27, 28 or 29"));
    tetracheilostoma_adc *adc = mp_obj_malloc(tetracheilostoma_adc, type);
    adc->pin = pin;
    return MP_OBJ_FROM_PTR(adc);
}

static mp_obj_t adc_read_u16(mp_obj_t self)
{
    (void)self;
    /* Stable midrange input for battery and analog-reading game code. */
    return MP_OBJ_NEW_SMALL_INT(36000);
}
static MP_DEFINE_CONST_FUN_OBJ_1(adc_read_u16_obj, adc_read_u16);

static void pwm_update_output(tetracheilostoma_pwm *pwm)
{
    if (pwm->pin != 28) return;
    if (pwm->raw_pwm_registers) {
        bool should_play = pwm->active && pwm->frequency != 0 &&
                           pwm->frequency <= 20000 && pwm->duty != 0;
        if (!should_play) {
            if (pwm_tone_started && pwm_stop != NULL) {
                if (!pwm_stop(pwm_context))
                    mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM audio stop failed"));
                pwm_tone_started = false;
            }
            return;
        }
        if (pwm_play != NULL && (!pwm_tone_started || pwm_tone_frequency != pwm->frequency)) {
            if (!pwm_play(pwm_context, pwm->frequency, UINT32_MAX))
                mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM audio start failed"));
            pwm_tone_started = true;
            pwm_tone_frequency = pwm->frequency;
        }
        return;
    }
    if (pwm->pin == 28 && pwm_sample != NULL) {
        if (pwm_tone_started && pwm_stop != NULL) {
            if (!pwm_stop(pwm_context))
                mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM audio stop failed"));
            pwm_tone_started = false;
        }
        if (!pwm_sample(pwm_context, pwm->active ? pwm->duty : 0))
            mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM sample queue failed"));
        return;
    }
    /* The host audio bridge emits square tones, not high-frequency PWM carriers. */
    bool should_play = pwm->active && pwm->frequency != 0 && pwm->frequency <= 20000 && pwm->duty != 0;
    if (!should_play) {
        if (pwm_tone_started && pwm_stop != NULL) {
            if (!pwm_stop(pwm_context))
                mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM audio stop failed"));
            pwm_tone_started = false;
        }
        return;
    }
    if (pwm_play != NULL && (!pwm_tone_started || pwm_tone_frequency != pwm->frequency)) {
        if (!pwm_play(pwm_context, pwm->frequency, UINT32_MAX))
            mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM audio start failed"));
        pwm_tone_started = true;
        pwm_tone_frequency = pwm->frequency;
    }
}

static mp_obj_t pwm_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("pin"), MP_ARG_REQUIRED | MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("freq"), MP_ARG_INT, { .u_int = 5000 } },
        { qstr_from_str("duty_u16"), MP_ARG_INT, { .u_int = 0 } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    mp_int_t pin = mp_obj_is_type(values[0].u_obj, &pin_type) ?
                   mp_obj_get_int(((tetracheilostoma_pin *)MP_OBJ_TO_PTR(values[0].u_obj))->id) :
                   mp_obj_get_int(values[0].u_obj);
    if (pin < 0 || pin > 29)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("PWM pin must be between 0 and 29"));
    if (values[1].u_int <= 0 || (uint64_t)values[1].u_int > UINT32_MAX ||
        values[2].u_int < 0 || values[2].u_int > UINT16_MAX)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid PWM frequency or duty"));
    tetracheilostoma_pwm *pwm = mp_obj_malloc(tetracheilostoma_pwm, type);
    *pwm = (tetracheilostoma_pwm){ .base = { type }, .pin = pin,
                                    .frequency = (uint32_t)values[1].u_int,
                                    .duty = (uint16_t)values[2].u_int, .active = true };
    if (pin == 28) pwm_pin28 = pwm;
    pwm_update_output(pwm);
    return MP_OBJ_FROM_PTR(pwm);
}

static void pwm_require_active(tetracheilostoma_pwm *pwm)
{
    if (!pwm->active) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("PWM is deinitialized"));
}

static mp_obj_t pwm_freq(size_t n_args, const mp_obj_t *args)
{
    tetracheilostoma_pwm *pwm = MP_OBJ_TO_PTR(args[0]);
    pwm_require_active(pwm);
    if (n_args == 1) return mp_obj_new_int_from_uint(pwm->frequency);
    mp_int_t frequency = mp_obj_get_int(args[1]);
    if (frequency <= 0 || (uint64_t)frequency > UINT32_MAX)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid PWM frequency"));
    pwm->frequency = (uint32_t)frequency;
    pwm_update_output(pwm);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(pwm_freq_obj, 1, 2, pwm_freq);

static mp_obj_t pwm_duty_u16(size_t n_args, const mp_obj_t *args)
{
    tetracheilostoma_pwm *pwm = MP_OBJ_TO_PTR(args[0]);
    if (n_args == 1) return MP_OBJ_NEW_SMALL_INT(pwm->duty);
    mp_int_t duty = mp_obj_get_int(args[1]);
    if (duty < 0 || duty > UINT16_MAX)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("PWM duty_u16 must be between 0 and 65535"));
    pwm->duty = (uint16_t)duty;
    /* RP2 duty setters re-enable a slice after PWM.deinit(). */
    pwm->active = true;
    pwm_update_output(pwm);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(pwm_duty_u16_obj, 1, 2, pwm_duty_u16);

static mp_obj_t pwm_init(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("freq"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("duty_u16"), MP_ARG_INT, { .u_int = -1 } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    tetracheilostoma_pwm *pwm = MP_OBJ_TO_PTR(args[0]);
    mp_arg_parse_all(n_args - 1, args + 1, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    if ((values[0].u_int != 0 && (values[0].u_int < 0 || (uint64_t)values[0].u_int > UINT32_MAX)) ||
        values[1].u_int < -1 || values[1].u_int > UINT16_MAX)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid PWM frequency or duty"));
    if (values[0].u_int != 0) pwm->frequency = (uint32_t)values[0].u_int;
    if (values[1].u_int != -1) pwm->duty = (uint16_t)values[1].u_int;
    pwm->active = true;
    pwm_update_output(pwm);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pwm_init_obj, 1, pwm_init);

static mp_obj_t pwm_deinit(mp_obj_t self)
{
    tetracheilostoma_pwm *pwm = MP_OBJ_TO_PTR(self);
    pwm->active = false;
    pwm_update_output(pwm);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(pwm_deinit_obj, pwm_deinit);

static uint64_t timer_now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static uint64_t timer_idle_timeout_ns(void)
{
    uint64_t now, timeout = UINT64_MAX;
    if (timer_count == 0) return timeout;
    now = timer_now_ns();
    if (now == 0) return 0;
    for (size_t i = 0; i < timer_count; ++i) {
        tetracheilostoma_timer *timer = timers[i];
        uint64_t remaining;
        if (!timer->active) continue;
        if (timer->deadline_ns <= now) return 0;
        remaining = timer->deadline_ns - now;
        if (remaining < timeout) timeout = remaining;
    }
    return timeout;
}

static mp_obj_t machine_idle(void)
{
    if (active_config != NULL && active_config->idle != NULL) {
        active_config->idle(active_config->context, timer_idle_timeout_ns());
        return mp_const_none;
    }
    return mp_call_function_0(platform_idle);
}
static MP_DEFINE_CONST_FUN_OBJ_0(machine_idle_obj, machine_idle);

static void timer_register(tetracheilostoma_timer *timer)
{
    size_t i;
    for (i = 0; i < timer_count; ++i) {
        if (timers[i] == timer) return;
    }
    for (i = 0; i < timer_count; ++i) {
        if (!timers[i]->active) {
            timers[i] = timer;
            return;
        }
    }
    if (timer_count == TIMER_MAX_INSTANCES)
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("too many active Timer objects"));
    timers[timer_count++] = timer;
}

static mp_obj_t timer_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("id"), MP_ARG_OBJ, { .u_obj = MP_OBJ_NEW_SMALL_INT(-1) } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all_kw_array(n_args, n_kw, args, MP_ARRAY_SIZE(allowed), allowed, values);
    tetracheilostoma_timer *timer = mp_obj_malloc(tetracheilostoma_timer, type);
    *timer = (tetracheilostoma_timer){ .base = { type }, .id = mp_obj_get_int(values[0].u_obj),
                                       .callback = mp_const_none };
    return MP_OBJ_FROM_PTR(timer);
}

static mp_obj_t timer_init(size_t n_args, const mp_obj_t *args, mp_map_t *kw_args)
{
    mp_arg_t allowed[] = {
        { qstr_from_str("mode"), MP_ARG_INT, { .u_int = TIMER_PERIODIC } },
        { qstr_from_str("period"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("freq"), MP_ARG_INT, { .u_int = 0 } },
        { qstr_from_str("callback"), MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { qstr_from_str("hard"), MP_ARG_BOOL, { .u_bool = false } },
    };
    mp_arg_val_t values[MP_ARRAY_SIZE(allowed)];
    tetracheilostoma_timer *timer = MP_OBJ_TO_PTR(args[0]);
    uint64_t period_ns;
    mp_arg_parse_all(n_args - 1, args + 1, kw_args, MP_ARRAY_SIZE(allowed), allowed, values);
    if (values[0].u_int != TIMER_ONE_SHOT && values[0].u_int != TIMER_PERIODIC)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("invalid Timer mode"));
    if (values[1].u_int < 0 || values[2].u_int < 0 ||
        (values[1].u_int == 0) == (values[2].u_int == 0))
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("specify a positive period or freq"));
    if (values[2].u_int != 0) {
        if ((uint64_t)values[2].u_int > UINT64_C(1000000000))
            mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("Timer frequency is too high"));
        period_ns = UINT64_C(1000000000) / (uint64_t)values[2].u_int;
    } else {
        if ((uint64_t)values[1].u_int > UINT64_MAX / UINT64_C(1000000))
            mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("Timer period is too long"));
        period_ns = (uint64_t)values[1].u_int * UINT64_C(1000000);
    }
    if (period_ns == 0)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("Timer period is too short"));
    timer->periodic = values[0].u_int == TIMER_PERIODIC;
    timer->period_ns = period_ns;
    timer->callback = values[3].u_obj;
    timer->active = false;
    if (timer->callback != mp_const_none) {
        timer_register(timer);
        uint64_t now = timer_now_ns();
        if (period_ns > UINT64_MAX - now)
            mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("Timer period is too long"));
        timer->deadline_ns = now + period_ns;
        timer->active = true;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(timer_init_obj, 1, timer_init);

static mp_obj_t timer_deinit(mp_obj_t self)
{
    tetracheilostoma_timer *timer = MP_OBJ_TO_PTR(self);
    timer->active = false;
    timer->callback = mp_const_none;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(timer_deinit_obj, timer_deinit);

void tetracheilostoma_machine_compat_poll(void)
{
    /* Timer callbacks belong to the runtime's main thread and may themselves
     * execute bytecode or yield a frame. Do not recursively dispatch them. */
    if (timer_count == 0 || !pthread_equal(timer_owner, pthread_self()) || timer_polling) return;
    uint64_t now = timer_now_ns();
    if (now == 0) return;
    timer_polling = true;
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        for (size_t i = 0; i < timer_count; ++i) {
            tetracheilostoma_timer *timer = timers[i];
            if (!timer->active || now < timer->deadline_ns) continue;
            if (timer->periodic) {
                uint64_t elapsed_periods = (now - timer->deadline_ns) / timer->period_ns + 1;
                timer->deadline_ns += elapsed_periods * timer->period_ns;
            } else {
                timer->active = false;
            }
            mp_call_function_1(timer->callback, MP_OBJ_FROM_PTR(timer));
        }
        nlr_pop();
        timer_polling = false;
    } else {
        timer_polling = false;
        nlr_jump(nlr.ret_val);
    }
}

static mp_int_t machine_frequency_hz = 125000000;
static bool machine_reset_requested;
static bool machine_soft_reset_requested;

static mp_obj_t machine_reset(void)
{
    machine_reset_requested = true;
    mp_raise_type(&mp_type_KeyboardInterrupt);
}
static MP_DEFINE_CONST_FUN_OBJ_0(machine_reset_obj, machine_reset);

static mp_obj_t machine_soft_reset(void)
{
    machine_soft_reset_requested = true;
    mp_raise_type(&mp_type_SystemExit);
}
static MP_DEFINE_CONST_FUN_OBJ_0(machine_soft_reset_obj, machine_soft_reset);

static mp_obj_t machine_unique_id(void)
{
    mp_raise_msg(&mp_type_NotImplementedError,
                 MP_ERROR_TEXT("machine.unique_id has no host board identity"));
}
static MP_DEFINE_CONST_FUN_OBJ_0(machine_unique_id_obj, machine_unique_id);

void tetracheilostoma_machine_compat_set_audio(tetracheilostoma_pwm_play_fn play,
                                               tetracheilostoma_pwm_stop_fn stop,
                                               tetracheilostoma_machine_pwm_sample_fn sample, void *context)
{
    pwm_play = play;
    pwm_stop = stop;
    pwm_sample = sample;
    pwm_context = context;
}

void tetracheilostoma_machine_compat_detach(void)
{
    if (pwm_tone_started && pwm_stop != NULL) pwm_stop(pwm_context);
    pwm_tone_started = false;
    pwm_tone_frequency = 0;
    pwm_play = NULL;
    pwm_stop = NULL;
    pwm_sample = NULL;
    pwm_context = NULL;
}

bool tetracheilostoma_machine_reset_requested(void)
{
    return machine_reset_requested;
}

bool tetracheilostoma_machine_soft_reset_requested(void)
{
    return machine_soft_reset_requested;
}

static mp_obj_t machine_freq(size_t n_args, const mp_obj_t *args)
{
    if (n_args == 1) {
        mp_int_t frequency = mp_obj_get_int(args[0]);
        if (frequency != 48000000 && frequency != 100000000 &&
            frequency != 125000000 && frequency != 133000000 &&
            frequency != 200000000 && frequency != 220000000 &&
            frequency != 250000000 && frequency != 270000000 &&
            frequency != 280000000 && frequency != 300000000)
            mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("cannot change frequency"));
        machine_frequency_hz = frequency;
        return mp_const_none;
    }
    return MP_OBJ_NEW_SMALL_INT(machine_frequency_hz);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(machine_freq_obj, 0, 1, machine_freq);

static void dict_set(mp_obj_t dict, const char *key, mp_obj_t value)
{
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(qstr_from_str(key)), value);
}

static mp_obj_t unsupported_mem_subscr(mp_obj_t self, mp_obj_t index, mp_obj_t value)
{
    tetracheilostoma_mem *memory = MP_OBJ_TO_PTR(self);
    mp_int_t address = mp_obj_get_int_truncated(index);
    if (memory->element_size != 4)
        mp_raise_msg(&mp_type_NotImplementedError,
                     MP_ERROR_TEXT("machine.mem8 and machine.mem16 are unsupported"));
    if ((address & 3) != 0)
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("machine.mem32 address is unaligned"));
    if (value == MP_OBJ_SENTINEL) {
        uint32_t register_value;
        if (tetracheilostoma_guest_read32((uint32_t)address, &register_value))
            return mp_obj_new_int_from_uint(register_value);
        if ((uint32_t)address == UINT32_C(0xd0000010))
            return mp_obj_new_int_from_uint(sio_gpio_out);
        if ((uint32_t)address == UINT32_C(0x4005007c))
            return mp_obj_new_int_from_uint(pwm_slice6_divider);
        if ((uint32_t)address == UINT32_C(0x40050088))
            return mp_obj_new_int_from_uint(pwm_slice6_top);
    } else if (value != MP_OBJ_NULL) {
        uint32_t written = (uint32_t)mp_obj_get_int_truncated(value);
        switch ((uint32_t)address) {
            case UINT32_C(0xd0000010): sio_gpio_out = written; return mp_const_none;
            case UINT32_C(0xd0000014): sio_gpio_out |= written; return mp_const_none;
            case UINT32_C(0xd0000018): sio_gpio_out &= ~written; return mp_const_none;
            case UINT32_C(0xd000001c): sio_gpio_out ^= written; return mp_const_none;
            case UINT32_C(0x4005007c):
                pwm_slice6_divider = written & UINT32_C(0x0fff);
                if (pwm_pin28 != NULL) {
                    pwm_pin28->raw_pwm_registers = true;
                    if (pwm_slice6_divider >= 16 && pwm_slice6_top <= UINT16_MAX) {
                        uint64_t frequency = (uint64_t)machine_frequency_hz * 16 /
                                             ((uint64_t)pwm_slice6_divider * (pwm_slice6_top + 1));
                        if (frequency != 0 && frequency <= UINT32_MAX)
                            pwm_pin28->frequency = (uint32_t)frequency;
                    }
                    pwm_update_output(pwm_pin28);
                }
                return mp_const_none;
            case UINT32_C(0x40050088):
                pwm_slice6_top = written & UINT32_C(0xffff);
                if (pwm_pin28 != NULL) {
                    pwm_pin28->raw_pwm_registers = true;
                    if (pwm_slice6_divider >= 16) {
                        uint64_t frequency = (uint64_t)machine_frequency_hz * 16 /
                                             ((uint64_t)pwm_slice6_divider * (pwm_slice6_top + 1));
                        if (frequency != 0 && frequency <= UINT32_MAX)
                            pwm_pin28->frequency = (uint32_t)frequency;
                    }
                    pwm_update_output(pwm_pin28);
                }
                return mp_const_none;
            default: break;
        }
    }
    mp_raise_msg(&mp_type_NotImplementedError,
                 MP_ERROR_TEXT("unsupported machine.mem32 address"));
}

void tetracheilostoma_machine_compat_register(const tetracheilostoma_config *config)
{
    active_config = config;
    machine_reset_requested = false;
    machine_soft_reset_requested = false;
    machine_frequency_hz = 125000000;
    pwm_pin28 = NULL;
    pwm_slice6_divider = 0;
    pwm_slice6_top = 0;
    timer_count = 0;
    timer_owner = pthread_self();
    timer_polling = false;
    mp_obj_t platform = mp_import_name(qstr_from_str("umachine"), mp_const_none,
                                       MP_OBJ_NEW_SMALL_INT(0));
    mp_obj_t machine = mp_obj_new_module(qstr_from_str("machine"));
    mp_obj_t pin_locals = mp_obj_new_dict(12);
    mp_obj_t spi_locals = mp_obj_new_dict(8);
    dict_set(pin_locals, "IN", MP_OBJ_NEW_SMALL_INT(0));
    dict_set(pin_locals, "OUT", MP_OBJ_NEW_SMALL_INT(1));
    dict_set(pin_locals, "OPEN_DRAIN", MP_OBJ_NEW_SMALL_INT(2));
    dict_set(pin_locals, "PULL_NONE", MP_OBJ_NEW_SMALL_INT(0));
    dict_set(pin_locals, "PULL_UP", MP_OBJ_NEW_SMALL_INT(1));
    dict_set(pin_locals, "PULL_DOWN", MP_OBJ_NEW_SMALL_INT(2));
    dict_set(pin_locals, "init", MP_OBJ_FROM_PTR(&pin_init_obj));
    dict_set(pin_locals, "value", MP_OBJ_FROM_PTR(&pin_value_obj));
    dict_set(pin_locals, "__call__", MP_OBJ_FROM_PTR(&pin_value_obj));
    dict_set(pin_locals, "on", MP_OBJ_FROM_PTR(&pin_on_obj));
    dict_set(pin_locals, "off", MP_OBJ_FROM_PTR(&pin_off_obj));
    dict_set(pin_locals, "toggle", MP_OBJ_FROM_PTR(&pin_toggle_obj));
    pin_type.name = qstr_from_str("Pin");
    pin_type.make_new = pin_make_new;
    pin_type.call = pin_call;
    pin_type.locals_dict = MP_OBJ_TO_PTR(pin_locals);

    dict_set(spi_locals, "MSB", MP_OBJ_NEW_SMALL_INT(0));
    dict_set(spi_locals, "LSB", MP_OBJ_NEW_SMALL_INT(1));
    dict_set(spi_locals, "init", MP_OBJ_FROM_PTR(&spi_init_obj));
    dict_set(spi_locals, "deinit", MP_OBJ_FROM_PTR(&spi_deinit_obj));
    dict_set(spi_locals, "write", MP_OBJ_FROM_PTR(&spi_write_obj));
    dict_set(spi_locals, "read", MP_OBJ_FROM_PTR(&spi_read_obj));
    dict_set(spi_locals, "readinto", MP_OBJ_FROM_PTR(&spi_readinto_obj));
    dict_set(spi_locals, "write_readinto", MP_OBJ_FROM_PTR(&spi_write_readinto_obj));
    spi_type.name = qstr_from_str("SPI");
    spi_type.make_new = spi_make_new;
    spi_type.locals_dict = MP_OBJ_TO_PTR(spi_locals);

    mp_obj_t uart_locals = mp_obj_new_dict(8);
    dict_set(uart_locals, "init", MP_OBJ_FROM_PTR(&uart_init_obj));
    dict_set(uart_locals, "deinit", MP_OBJ_FROM_PTR(&uart_deinit_obj));
    dict_set(uart_locals, "any", MP_OBJ_FROM_PTR(&uart_any_obj));
    dict_set(uart_locals, "read", MP_OBJ_FROM_PTR(&uart_read_obj));
    dict_set(uart_locals, "readinto", MP_OBJ_FROM_PTR(&uart_readinto_obj));
    dict_set(uart_locals, "write", MP_OBJ_FROM_PTR(&uart_write_obj));
    dict_set(uart_locals, "txdone", MP_OBJ_FROM_PTR(&uart_txdone_obj));
    dict_set(uart_locals, "flush", MP_OBJ_FROM_PTR(&uart_flush_obj));
    uart_type.name = qstr_from_str("UART");
    uart_type.make_new = uart_make_new;
    uart_type.locals_dict = MP_OBJ_TO_PTR(uart_locals);

    mp_obj_t adc_locals = mp_obj_new_dict(1);
    dict_set(adc_locals, "read_u16", MP_OBJ_FROM_PTR(&adc_read_u16_obj));
    adc_type.name = qstr_from_str("ADC");
    adc_type.make_new = adc_make_new;
    adc_type.locals_dict = MP_OBJ_TO_PTR(adc_locals);

    mp_obj_t pwm_locals = mp_obj_new_dict(4);
    dict_set(pwm_locals, "init", MP_OBJ_FROM_PTR(&pwm_init_obj));
    dict_set(pwm_locals, "deinit", MP_OBJ_FROM_PTR(&pwm_deinit_obj));
    dict_set(pwm_locals, "freq", MP_OBJ_FROM_PTR(&pwm_freq_obj));
    dict_set(pwm_locals, "duty_u16", MP_OBJ_FROM_PTR(&pwm_duty_u16_obj));
    pwm_type.name = qstr_from_str("PWM");
    pwm_type.make_new = pwm_make_new;
    pwm_type.locals_dict = MP_OBJ_TO_PTR(pwm_locals);

    mp_obj_t timer_locals = mp_obj_new_dict(4);
    dict_set(timer_locals, "ONE_SHOT", MP_OBJ_NEW_SMALL_INT(TIMER_ONE_SHOT));
    dict_set(timer_locals, "PERIODIC", MP_OBJ_NEW_SMALL_INT(TIMER_PERIODIC));
    dict_set(timer_locals, "init", MP_OBJ_FROM_PTR(&timer_init_obj));
    dict_set(timer_locals, "deinit", MP_OBJ_FROM_PTR(&timer_deinit_obj));
    timer_type.name = qstr_from_str("Timer");
    timer_type.make_new = timer_make_new;
    timer_type.locals_dict = MP_OBJ_TO_PTR(timer_locals);

    machine_mem_type.name = qstr_from_str("machine_mem");
    machine_mem_type.subscr = unsupported_mem_subscr;
    sio_gpio_out = 0;
    tetracheilostoma_add_attribute(machine, "mem8", MP_OBJ_FROM_PTR(&machine_mem8));
    tetracheilostoma_add_attribute(machine, "mem16", MP_OBJ_FROM_PTR(&machine_mem16));
    tetracheilostoma_add_attribute(machine, "mem32", MP_OBJ_FROM_PTR(&machine_mem32));
    platform_idle = mp_load_attr(platform, qstr_from_str("idle"));
    tetracheilostoma_add_attribute(machine, "idle", config != NULL && config->idle != NULL ?
                                     MP_OBJ_FROM_PTR(&machine_idle_obj) : platform_idle);
    tetracheilostoma_add_attribute(machine, "PinBase", mp_load_attr(platform, qstr_from_str("PinBase")));
    tetracheilostoma_add_attribute(machine, "Signal", mp_load_attr(platform, qstr_from_str("Signal")));
    tetracheilostoma_add_attribute(machine, "Pin", MP_OBJ_FROM_PTR(&pin_type));
    tetracheilostoma_add_attribute(machine, "SPI", MP_OBJ_FROM_PTR(&spi_type));
    tetracheilostoma_add_attribute(machine, "UART", MP_OBJ_FROM_PTR(&uart_type));
    tetracheilostoma_add_attribute(machine, "ADC", MP_OBJ_FROM_PTR(&adc_type));
    tetracheilostoma_add_attribute(machine, "PWM", MP_OBJ_FROM_PTR(&pwm_type));
    tetracheilostoma_add_attribute(machine, "Timer", MP_OBJ_FROM_PTR(&timer_type));
    tetracheilostoma_add_attribute(machine, "freq", MP_OBJ_FROM_PTR(&machine_freq_obj));
    tetracheilostoma_add_attribute(machine, "reset", MP_OBJ_FROM_PTR(&machine_reset_obj));
    tetracheilostoma_add_attribute(machine, "soft_reset", MP_OBJ_FROM_PTR(&machine_soft_reset_obj));
    tetracheilostoma_add_attribute(machine, "unique_id", MP_OBJ_FROM_PTR(&machine_unique_id_obj));
    {
        mp_obj_t locals[] = { pin_locals, spi_locals, uart_locals, adc_locals, pwm_locals, timer_locals };
        tetracheilostoma_add_attribute(machine, "_compat_type_locals",
                                       mp_obj_new_tuple(MP_ARRAY_SIZE(locals), locals));
    }
}
