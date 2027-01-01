// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "usermods/vm_hook/vm_hook.h"
#include "display.h"
#include "buttons.h"
#include "module.h"
#include "py/mperrno.h"
#include "extmod/vfs.h"

#include <errno.h>
#include <math.h>
#include <string.h>
#include <time.h>

static const tetracheilostoma_config *active_config;
static mp_obj_t active_display;
static qstr text_bitmap_file, text_width, text_height, text_spacing, text_count;
static qstr sprite_fields[8];
static uint64_t frame_period_ms;
static uint64_t last_update_ms;
static bool has_last_update, panel_inverted, panel_powered;

static mp_obj_t display_fill(mp_obj_t color)
{
    mp_int_t value = mp_obj_get_int(color);
    if (value >= THUMBY_COLOR_BLACK && value <= THUMBY_COLOR_LIGHTGRAY)
        thumby_framebuffer_fill(active_config->framebuffer, (int)value);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(display_fill_obj, display_fill);

static mp_obj_t display_set_pixel(mp_obj_t x, mp_obj_t y, mp_obj_t color)
{
    mp_int_t x_value = mp_obj_get_int(x);
    mp_int_t y_value = mp_obj_get_int(y);
    mp_int_t color_value = mp_obj_get_int(color);
    if (x_value >= 0 && x_value < THUMBY_WIDTH && y_value >= 0 && y_value < THUMBY_HEIGHT &&
        color_value >= THUMBY_COLOR_BLACK && color_value <= THUMBY_COLOR_LIGHTGRAY) {
        thumby_framebuffer_set(active_config->framebuffer, (int)x_value, (int)y_value, (int)color_value);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(display_set_pixel_obj, display_set_pixel);

static mp_obj_t display_get_pixel(mp_obj_t x, mp_obj_t y)
{
    mp_int_t x_value = mp_obj_get_int(x);
    mp_int_t y_value = mp_obj_get_int(y);
    int color = 0;
    if (x_value >= 0 && x_value < THUMBY_WIDTH && y_value >= 0 && y_value < THUMBY_HEIGHT) {
        thumby_framebuffer_get(active_config->framebuffer, (int)x_value, (int)y_value, &color);
    }
    return MP_OBJ_NEW_SMALL_INT(color);
}
static MP_DEFINE_CONST_FUN_OBJ_2(display_get_pixel_obj, display_get_pixel);

static mp_obj_t display_fill_rect(size_t count, const mp_obj_t *args)
{
    int x = tetracheilostoma_int(args[0]);
    int y = tetracheilostoma_int(args[1]);
    int width = tetracheilostoma_int(args[2]);
    int height = tetracheilostoma_int(args[3]);
    mp_int_t color = mp_obj_get_int(args[4]);
    (void)count;
    if (color >= THUMBY_COLOR_BLACK && color <= THUMBY_COLOR_LIGHTGRAY)
        thumby_framebuffer_fill_rect(active_config->framebuffer, x, y, width, height, (int)color);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_fill_rect_obj, 5, 5, display_fill_rect);

static mp_obj_t display_line(size_t count, const mp_obj_t *args)
{
    int x1 = tetracheilostoma_int(args[0]), y1 = tetracheilostoma_int(args[1]);
    int x2 = tetracheilostoma_int(args[2]), y2 = tetracheilostoma_int(args[3]);
    mp_int_t color = mp_obj_get_int(args[4]);
    (void)count;
    if (color >= THUMBY_COLOR_BLACK && color <= THUMBY_COLOR_LIGHTGRAY)
        thumby_framebuffer_line(active_config->framebuffer, x1, y1, x2, y2, (int)color);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_line_obj, 5, 5, display_line);

static mp_obj_t display_rect(size_t count, const mp_obj_t *args)
{
    int x = tetracheilostoma_int(args[0]), y = tetracheilostoma_int(args[1]);
    int width = tetracheilostoma_int(args[2]), height = tetracheilostoma_int(args[3]);
    mp_int_t color = mp_obj_get_int(args[4]);
    (void)count;
    if (color >= THUMBY_COLOR_BLACK && color <= THUMBY_COLOR_LIGHTGRAY)
        thumby_framebuffer_rect(active_config->framebuffer, x, y, width, height, (int)color);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_rect_obj, 5, 5, display_rect);

/* Viper bitmap reads beyond the supplied object have no defined value. Match
 * the bounded ptr8 fallback by treating those bytes as zero, without allocating
 * a potentially huge padded bitmap. */
static bool display_blit_short(const mp_buffer_info_t *low, const mp_buffer_info_t *high,
                               const mp_buffer_info_t *mask, int x, int y, int width, int height,
                               mp_int_t key, bool mirror_x, bool mirror_y)
{
    int64_t left = x, top = y, right = left + width, bottom = top + height;
    if (width < 0 || height < 0) return false;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
    if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
    for (int64_t py = top; py < bottom; ++py) {
        for (int64_t px = left; px < right; ++px) {
            size_t sx = (size_t)(px - x), sy = (size_t)(py - y), offset = 0;
            unsigned bit, color = 0;
            bool addressable;
            if (mirror_x) sx = (size_t)width - 1 - sx;
            if (mirror_y) sy = (size_t)height - 1 - sy;
            addressable = sy / 8 <= (SIZE_MAX - sx) / (size_t)width;
            if (addressable) offset = (sy / 8) * (size_t)width + sx;
            bit = (unsigned)(sy % 8);
            if (mask != NULL && (!addressable || offset >= mask->len ||
                ((((const uint8_t *)mask->buf)[offset] >> bit) & 1u) == 0)) continue;
            if (addressable && offset < low->len)
                color = (((const uint8_t *)low->buf)[offset] >> bit) & 1u;
            if (high != NULL && addressable && offset < high->len)
                color |= ((((const uint8_t *)high->buf)[offset] >> bit) & 1u) << 1;
            if (mask != NULL || key == -1 || color != (unsigned)key)
                thumby_framebuffer_set(active_config->framebuffer, (int)px, (int)py, (int)color);
        }
    }
    return true;
}

static bool display_blit_2bpp(mp_obj_t bitmap, int x, int y, int width, int height,
                              int key, bool mirror_x, bool mirror_y)
{
    mp_obj_t *planes;
    mp_buffer_info_t low, high;
    int64_t left = x, top = y, right = left + width, bottom = top + height;
    int64_t px, py;
    size_t required;
    if (width < 0 || height < 0) return false;
    if (width == 0 || height == 0) return true;
    mp_obj_get_array_fixed_n(bitmap, 2, &planes);
    mp_get_buffer_raise(planes[0], &low, MP_BUFFER_READ);
    mp_get_buffer_raise(planes[1], &high, MP_BUFFER_READ);
    if (((size_t)height + 7u) / 8u > SIZE_MAX / (size_t)width)
        return display_blit_short(&low, &high, NULL, x, y, width, height, key, mirror_x, mirror_y);
    required = (size_t)width * (((size_t)height + 7u) / 8u);
    if (low.len < required || high.len < required)
        return display_blit_short(&low, &high, NULL, x, y, width, height, key, mirror_x, mirror_y);
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
    if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
    for (py = top; py < bottom; ++py) {
        for (px = left; px < right; ++px) {
            size_t sx = (size_t)(px - x), sy = (size_t)(py - y);
            size_t offset;
            int color;
            if (mirror_x) sx = (size_t)width - 1u - sx;
            if (mirror_y) sy = (size_t)height - 1u - sy;
            offset = (sy / 8u) * (size_t)width + sx;
            color = ((((const uint8_t *)low.buf)[offset] >> (sy % 8u)) & 1u) |
                    (((((const uint8_t *)high.buf)[offset] >> (sy % 8u)) & 1u) << 1);
            if (key == -1 || color != key)
                thumby_framebuffer_set(active_config->framebuffer, (int)px, (int)py, color);
        }
    }
    return true;
}

static mp_obj_t display_blit(size_t count, const mp_obj_t *args)
{
    int x = tetracheilostoma_int(args[1]), y = tetracheilostoma_int(args[2]);
    int width = tetracheilostoma_int(args[3]), height = tetracheilostoma_int(args[4]);
    mp_int_t key = mp_obj_get_int(args[5]);
    bool mirror_x = mp_obj_get_int(args[6]) == 1;
    bool mirror_y = mp_obj_get_int(args[7]) == 1;
    (void)count;
    if (mp_obj_is_type(args[0], &mp_type_tuple) || mp_obj_is_type(args[0], &mp_type_list)) {
        if (!display_blit_2bpp(args[0], x, y, width, height, key, mirror_x, mirror_y))
            mp_raise_ValueError(MP_ERROR_TEXT("invalid 2bpp bitmap size"));
        return mp_const_none;
    }
    mp_buffer_info_t bitmap;
    mp_get_buffer_raise(args[0], &bitmap, MP_BUFFER_READ);
    if (!thumby_framebuffer_blit(active_config->framebuffer, bitmap.buf, bitmap.len,
                                 x, y, width, height, key == 0 ? 0 : key == 1 ? 1 : -1,
                                 mirror_x, mirror_y) &&
        !display_blit_short(&bitmap, NULL, NULL, x, y, width, height,
                            key == 0 ? 0 : key == 1 ? 1 : -1, mirror_x, mirror_y))
        mp_raise_ValueError(MP_ERROR_TEXT("invalid bitmap dimensions"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_blit_obj, 8, 8, display_blit);

static mp_obj_t display_blit_mask(size_t count, const mp_obj_t *args)
{
    mp_buffer_info_t bitmap, mask;
    int x = tetracheilostoma_int(args[1]), y = tetracheilostoma_int(args[2]);
    int width = tetracheilostoma_int(args[3]), height = tetracheilostoma_int(args[4]);
    bool mirror_x = mp_obj_get_int(args[6]) == 1;
    bool mirror_y = mp_obj_get_int(args[7]) == 1;
    (void)count;
    (void)mp_obj_get_int(args[5]);
    mp_get_buffer_raise(args[0], &bitmap, MP_BUFFER_READ);
    mp_get_buffer_raise(args[8], &mask, MP_BUFFER_READ);
    if (!thumby_framebuffer_blit_mask(active_config->framebuffer, bitmap.buf, bitmap.len,
                                      mask.buf, mask.len, x, y, width, height, mirror_x, mirror_y) &&
        !display_blit_short(&bitmap, NULL, &mask, x, y, width, height, -1, mirror_x, mirror_y))
        mp_raise_ValueError(MP_ERROR_TEXT("invalid bitmap dimensions"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_blit_mask_obj, 9, 9, display_blit_mask);

static mp_obj_t display_draw_sprite(size_t count, const mp_obj_t *args)
{
    mp_obj_t blit_args[9];
    size_t i;
    for (i = 0; i < 8; ++i)
        blit_args[i] = mp_load_attr(args[0], sprite_fields[i]);
    blit_args[1] = mp_call_function_1(MP_OBJ_FROM_PTR(&mp_type_int), blit_args[1]);
    blit_args[2] = mp_call_function_1(MP_OBJ_FROM_PTR(&mp_type_int), blit_args[2]);
    if (count == 2) {
        blit_args[8] = mp_load_attr(args[1], sprite_fields[0]);
        return display_blit_mask(9, blit_args);
    }
    return display_blit(8, blit_args);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_draw_sprite_obj, 1, 1, display_draw_sprite);
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_draw_sprite_mask_obj, 2, 2, display_draw_sprite);

static void display_draw_stream_text(mp_obj_t display, mp_obj_t stream, const byte *text, size_t length,
                                     int width, int height, int spacing, int glyph_count,
                                     int x, int y, int color)
{
    mp_obj_t bitmap = mp_load_attr(display, qstr_from_str("textBitmap"));
    mp_buffer_info_t data;
    int64_t position = x, step = (int64_t)width + spacing;
    size_t i;
    const uint8_t space = ' ';
    if (width <= 0 || height <= 0 || glyph_count < 0)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid font metadata"));
    if (glyph_count == 0)
        return;
    mp_get_buffer_raise(bitmap, &data, MP_BUFFER_WRITE);
    if (data.len != (size_t)width)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid font bitmap size"));
    for (i = 0; i < length && text[i] != 0; ++i) {
        size_t glyph;
        if (text[i] >= 32 && (glyph = (size_t)text[i] - 32) < (size_t)glyph_count &&
            position > -(int64_t)width && position < THUMBY_WIDTH &&
            (int64_t)y + height > 0 && y < THUMBY_HEIGHT) {
            mp_obj_t read_count;
            if (glyph > SIZE_MAX / (size_t)width)
                mp_raise_msg(&mp_type_OverflowError, MP_ERROR_TEXT("font offset too large"));
            mp_call_function_1(mp_load_attr(stream, qstr_from_str("seek")),
                               mp_obj_new_int_from_uint(glyph * (size_t)width));
            read_count = mp_call_function_1(mp_load_attr(stream, qstr_from_str("readinto")), bitmap);
            if (mp_obj_get_int(read_count) != width)
                mp_raise_ValueError(MP_ERROR_TEXT("incomplete font glyph"));
            /* Glyph buffers contain one byte per column. Missing rows above
             * that byte are zero, as for other bounded bitmap reads. */
            if (!thumby_framebuffer_text(active_config->framebuffer, data.buf, data.len, width,
                                         height > 8 ? 8 : height, spacing, &space, 1, (int)position, y, color))
                mp_raise_ValueError(MP_ERROR_TEXT("invalid font"));
        }
        if (step > 0 && position > INT64_MAX - step) position = INT64_MAX;
        else if (step < 0 && position < INT64_MIN - step) position = INT64_MIN;
        else position += step;
    }
}

static mp_obj_t display_draw_text(size_t count, const mp_obj_t *args)
{
    size_t length;
    const byte *text = mp_obj_str_get_data(args[0], &length);
    mp_obj_t display = active_display;
    mp_obj_t stream = mp_load_attr(display, text_bitmap_file);
    const uint8_t *font = active_config->default_font;
    size_t font_length = active_config->default_font_length;
    int width = tetracheilostoma_int(mp_load_attr(display, text_width));
    int height = tetracheilostoma_int(mp_load_attr(display, text_height));
    int spacing = tetracheilostoma_int(mp_load_attr(display, text_spacing));
    int glyph_count = tetracheilostoma_int(mp_load_attr(display, text_count));
    int x = tetracheilostoma_int(args[1]), y = tetracheilostoma_int(args[2]);
    mp_int_t color = mp_obj_get_int(args[3]);
    (void)count;
    if (color < THUMBY_COLOR_BLACK || color > THUMBY_COLOR_LIGHTGRAY)
        mp_raise_ValueError(MP_ERROR_TEXT("display color must be from 0 to 3"));
    if (stream != mp_const_none) {
        display_draw_stream_text(display, stream, text, length, width, height, spacing,
                                 glyph_count, x, y, (int)color);
        return mp_const_none;
    }
    if (font == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("default font unavailable"));
    if (width <= 0 || glyph_count <= 0 || (size_t)glyph_count > font_length / (size_t)width)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid font metadata"));
    if (!thumby_framebuffer_text(active_config->framebuffer, font, (size_t)glyph_count * (size_t)width,
                                 width, height > 8 ? 8 : height, spacing, text, length,
                                 x, y, (int)color))
        mp_raise_ValueError(MP_ERROR_TEXT("invalid font"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_draw_text_obj, 4, 4, display_draw_text);

static bool display_canonical_font(int width, int height, const uint8_t **font, size_t *length)
{
    const char *path = NULL;
    size_t i;
    if (width == 5 && height == 7 && active_config->default_font != NULL &&
        active_config->default_font_length != 0 &&
        active_config->default_font_length % (size_t)width == 0) {
        *font = active_config->default_font;
        *length = active_config->default_font_length;
        return true;
    }
    if (width == 3 && height == 5) path = "/lib/font3x5.bin";
    else if (width == 8 && height == 8) path = "/lib/font8x8.bin";
    if (path == NULL) return false;
    for (i = 0; i < active_config->font_count; ++i) {
        const tetracheilostoma_font *candidate = &active_config->fonts[i];
        if (candidate->path != NULL && strcmp(candidate->path, path) == 0 &&
            candidate->data != NULL && candidate->length != 0 &&
            candidate->length % (size_t)width == 0) {
            *font = candidate->data;
            *length = candidate->length;
            return true;
        }
    }
    return false;
}

static mp_obj_t display_set_font(size_t count, const mp_obj_t *args)
{
    static const char default_path[] = "/lib/font5x7.bin";
    mp_obj_t display = mp_obj_new_module(qstr_from_str("_thumbulator_display"));
    size_t path_length, i, font_length = 0;
    const byte *path = mp_obj_str_get_data(args[0], &path_length);
    const uint8_t *font = NULL;
    int width = tetracheilostoma_int(args[1]);
    int height = tetracheilostoma_int(args[2]);
    int spacing = tetracheilostoma_int(args[3]);
    mp_obj_t io, stream = mp_const_none, font_bytes, bitmap, width_obj, height_obj, spacing_obj, count_obj;
    (void)count;
    for (i = 0; i < active_config->font_count; ++i) {
        const tetracheilostoma_font *candidate = &active_config->fonts[i];
        if (strlen(candidate->path) == path_length && memcmp(candidate->path, path, path_length) == 0) {
            font = candidate->data;
            font_length = candidate->length;
            break;
        }
    }
    if (font == NULL && active_config->default_font != NULL &&
        path_length == sizeof(default_path) - 1 && memcmp(path, default_path, path_length) == 0) {
        font = active_config->default_font;
        font_length = active_config->default_font_length;
    }
    if (width <= 0 || height <= 0)
        mp_raise_ValueError(MP_ERROR_TEXT("invalid font dimensions"));
    if (font == NULL) {
        mp_obj_t open_args[] = { args[0], mp_obj_new_str("rb", 2) };
        mp_int_t size;
        stream = mp_vfs_open(2, open_args, (mp_map_t *)&mp_const_empty_map);
        mp_call_function_2(mp_load_attr(stream, qstr_from_str("seek")), MP_OBJ_NEW_SMALL_INT(0), MP_OBJ_NEW_SMALL_INT(2));
        size = mp_obj_get_int(mp_call_function_0(mp_load_attr(stream, qstr_from_str("tell"))));
        if (size < 0 || (size != 0 && ((size_t)size < (size_t)width ||
                                       (size_t)size % (size_t)width != 0))) {
            mp_call_function_0(mp_load_attr(stream, qstr_from_str("close")));
            mp_raise_ValueError(MP_ERROR_TEXT("invalid font dimensions"));
        }
        font_length = (size_t)size;
        mp_call_function_2(mp_load_attr(stream, qstr_from_str("seek")), MP_OBJ_NEW_SMALL_INT(0), MP_OBJ_NEW_SMALL_INT(0));
    } else {
        if (font_length != 0 && (font_length < (size_t)width || font_length % (size_t)width != 0))
            mp_raise_ValueError(MP_ERROR_TEXT("invalid font dimensions"));
        io = mp_import_name(qstr_from_str("io"), mp_const_none, MP_OBJ_NEW_SMALL_INT(0));
        font_bytes = mp_obj_new_bytes(font, font_length);
        stream = mp_call_function_1(mp_load_attr(io, qstr_from_str("BytesIO")), font_bytes);
    }
    if (font_length == 0 && active_config->empty_font_fallback) {
        const uint8_t *canonical_font;
        size_t canonical_length;
        if (display_canonical_font(width, height, &canonical_font, &canonical_length)) {
            if (stream != mp_const_none)
                mp_call_function_0(mp_load_attr(stream, qstr_from_str("close")));
            font = canonical_font;
            font_length = canonical_length;
            io = mp_import_name(qstr_from_str("io"), mp_const_none, MP_OBJ_NEW_SMALL_INT(0));
            font_bytes = mp_obj_new_bytes(font, font_length);
            stream = mp_call_function_1(mp_load_attr(io, qstr_from_str("BytesIO")), font_bytes);
        }
    }
    width_obj = mp_obj_new_int(width);
    height_obj = mp_obj_new_int(height);
    spacing_obj = mp_obj_new_int(spacing);
    count_obj = mp_obj_new_int_from_uint(font_length / (size_t)width);
    bitmap = mp_call_function_1(MP_OBJ_FROM_PTR(&mp_type_bytearray), width_obj);
    tetracheilostoma_add_attribute(display, "textBitmapSource", args[0]);
    tetracheilostoma_add_attribute(display, "textBitmapFile", stream);
    tetracheilostoma_add_attribute(display, "textWidth", width_obj);
    tetracheilostoma_add_attribute(display, "textHeight", height_obj);
    tetracheilostoma_add_attribute(display, "textSpaceWidth", spacing_obj);
    tetracheilostoma_add_attribute(display, "textCharCount", count_obj);
    tetracheilostoma_add_attribute(display, "textBitmap", bitmap);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(display_set_font_obj, 4, 4, display_set_font);

static uint64_t monotonic_ms(void)
{
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) mp_raise_OSError(errno);
    return (uint64_t)value.tv_sec * 1000u + (uint64_t)value.tv_nsec / 1000000u;
}

static mp_obj_t display_brightness(mp_obj_t value)
{
    mp_int_t level = mp_obj_get_int(value);
    if (level < 0) level = 0;
    if (level > 127) level = 127;
    if (active_config->brightness && !active_config->brightness(active_config->context, (uint8_t)level))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("display brightness failed"));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(display_brightness_obj, display_brightness);

static mp_obj_t display_set_fps(mp_obj_t value)
{
    mp_float_t fps = mp_obj_get_float(value);
    double period;
    if (!isfinite(fps))
        mp_raise_ValueError(MP_ERROR_TEXT("invalid frame rate"));
    mp_obj_t display = mp_obj_new_module(qstr_from_str("_thumbulator_display"));
    if (fps <= 0) {
        tetracheilostoma_add_attribute(display, "frameRate", MP_OBJ_NEW_SMALL_INT(0));
        frame_period_ms = 0;
        return mp_const_none;
    }
    period = nearbyint(1000.0 / fps);
    if (!isfinite(period) || period > INT_MAX)
        mp_raise_ValueError(MP_ERROR_TEXT("frame interval too long"));
    tetracheilostoma_add_attribute(display, "frameRate", value);
    frame_period_ms = (uint64_t)period;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(display_set_fps_obj, display_set_fps);

static mp_obj_t panel_invert(mp_obj_t value)
{
    panel_inverted = mp_obj_is_true(value);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(panel_invert_obj, panel_invert);

static mp_obj_t display_show(void)
{
    thumby_framebuffer inverted;
    const thumby_framebuffer *frame = active_config->framebuffer;
    if (active_config->present == NULL)
        mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("display presentation unavailable"));
    if (!panel_powered) {
        memset(&inverted, 0, sizeof(inverted));
        frame = &inverted;
    } else if (panel_inverted) {
        inverted = *frame;
        for (size_t i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i) inverted.pixels[i] ^= 0xff;
        frame = &inverted;
    }
    if (!active_config->present(active_config->context, frame))
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("display presentation failed"));
    thumbulator_vm_poll();
    mp_handle_pending(true);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(display_show_obj, display_show);

static mp_obj_t panel_poweroff(void)
{
    panel_powered = false;
    return active_config->present != NULL ? display_show() : mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(panel_poweroff_obj, panel_poweroff);

static mp_obj_t panel_poweron(void)
{
    panel_powered = true;
    return active_config->present != NULL ? display_show() : mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(panel_poweron_obj, panel_poweron);


static mp_obj_t display_update(void)
{
    uint64_t now;
    const struct timespec sleep_time = { 0, 1000000 };
    mp_obj_t display = mp_obj_new_module(qstr_from_str("_thumbulator_display"));
    display_set_fps(mp_load_attr(display, qstr_from_str("frameRate")));
    display_show();
    now = monotonic_ms();
    while (has_last_update && frame_period_ms > 0 && now - last_update_ms < frame_period_ms) {
        thumbulator_vm_poll();
        mp_handle_pending(true);
        if (frame_period_ms - (now - last_update_ms) > 1)
            tetracheilostoma_buttons_update_all();
        if (nanosleep(&sleep_time, NULL) != 0 && errno != EINTR) mp_raise_OSError(errno);
        now = monotonic_ms();
    }
    last_update_ms = now;
    has_last_update = true;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(display_update_obj, display_update);

typedef struct {
    mp_obj_base_t base;
    mp_obj_t buffer;
    mp_obj_t shading;
} tetracheilostoma_panel;
static qstr panel_buffer_qstr, panel_shading_qstr;

static void replace_panel_buffer(mp_obj_t destination, mp_obj_t source)
{
    mp_buffer_info_t from, to;
    if (source == MP_OBJ_NULL) {
        mp_raise_msg(&mp_type_AttributeError, MP_ERROR_TEXT("cannot delete display buffer"));
    }
    mp_get_buffer_raise(source, &from, MP_BUFFER_READ);
    mp_get_buffer_raise(destination, &to, MP_BUFFER_WRITE);
    if (from.len != THUMBY_FRAMEBUFFER_SIZE || to.len != THUMBY_FRAMEBUFFER_SIZE) {
        mp_raise_msg(&mp_type_ValueError, MP_ERROR_TEXT("display buffer must contain 360 bytes"));
    }
    memmove(to.buf, from.buf, THUMBY_FRAMEBUFFER_SIZE);
}

static void panel_attr(mp_obj_t self, qstr attr, mp_obj_t *dest)
{
    tetracheilostoma_panel *panel = MP_OBJ_TO_PTR(self);
    if (dest[0] == MP_OBJ_NULL) {
        if (attr == panel_buffer_qstr) dest[0] = panel->buffer;
        else if (attr == panel_shading_qstr) dest[0] = panel->shading;
        else if (attr == qstr_from_str("show")) dest[0] = MP_OBJ_FROM_PTR(&display_show_obj);
        else if (attr == qstr_from_str("invert")) dest[0] = MP_OBJ_FROM_PTR(&panel_invert_obj);
        else if (attr == qstr_from_str("poweroff")) dest[0] = MP_OBJ_FROM_PTR(&panel_poweroff_obj);
        else if (attr == qstr_from_str("poweron")) dest[0] = MP_OBJ_FROM_PTR(&panel_poweron_obj);
        return;
    }
    if (attr == panel_buffer_qstr) {
        replace_panel_buffer(panel->buffer, dest[1]);
        dest[0] = MP_OBJ_NULL;
    } else if (attr == panel_shading_qstr) {
        replace_panel_buffer(panel->shading, dest[1]);
        dest[0] = MP_OBJ_NULL;
    }
}

static mp_obj_type_t panel_type = {
    { &mp_type_type },
    .name = MP_QSTR_object,
    .attr = panel_attr
};

void tetracheilostoma_display_register(const tetracheilostoma_config *config)
{
    static const char *const sprite_field_names[] = { "bitmap", "x", "y", "width", "height",
                                                       "key", "mirrorX", "mirrorY" };
    mp_obj_t thumby = mp_obj_new_module(qstr_from_str("thumby"));
    mp_obj_t display = mp_obj_new_module(qstr_from_str("_thumbulator_display"));
    mp_obj_t graphics = mp_obj_new_module(qstr_from_str("thumbyGraphics"));
    tetracheilostoma_panel *panel = mp_obj_malloc(tetracheilostoma_panel, &panel_type);
    active_config = config;
    active_display = display;
    text_bitmap_file = qstr_from_str("textBitmapFile");
    text_width = qstr_from_str("textWidth");
    text_height = qstr_from_str("textHeight");
    text_spacing = qstr_from_str("textSpaceWidth");
    text_count = qstr_from_str("textCharCount");
    for (size_t i = 0; i < sizeof(sprite_fields) / sizeof(sprite_fields[0]); ++i)
        sprite_fields[i] = qstr_from_str(sprite_field_names[i]);
    frame_period_ms = 0;
    has_last_update = false;
    panel_inverted = false;
    panel_powered = true;
    tetracheilostoma_add_attribute(display, "frameRate", MP_OBJ_NEW_SMALL_INT(0));
    tetracheilostoma_add_attribute(display, "width", MP_OBJ_NEW_SMALL_INT(THUMBY_WIDTH));
    tetracheilostoma_add_attribute(display, "height", MP_OBJ_NEW_SMALL_INT(THUMBY_HEIGHT));
    tetracheilostoma_add_attribute(display, "BLACK", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_BLACK));
    tetracheilostoma_add_attribute(display, "WHITE", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_WHITE));
    tetracheilostoma_add_attribute(display, "DARKGRAY", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_DARKGRAY));
    tetracheilostoma_add_attribute(display, "LIGHTGRAY", MP_OBJ_NEW_SMALL_INT(THUMBY_COLOR_LIGHTGRAY));
    tetracheilostoma_add_attribute(display, "textWidth", MP_OBJ_NEW_SMALL_INT(5));
    tetracheilostoma_add_attribute(display, "textHeight", MP_OBJ_NEW_SMALL_INT(7));
    tetracheilostoma_add_attribute(display, "textSpaceWidth", MP_OBJ_NEW_SMALL_INT(1));
    tetracheilostoma_add_attribute(display, "textCharCount", mp_obj_new_int_from_uint(config->default_font_length / 5));
    tetracheilostoma_add_attribute(display, "textBitmapFile", mp_const_none);
    tetracheilostoma_add_attribute(display, "textBitmap",
                                     mp_call_function_1(MP_OBJ_FROM_PTR(&mp_type_bytearray), MP_OBJ_NEW_SMALL_INT(5)));
    tetracheilostoma_add_attribute(display, "fill", MP_OBJ_FROM_PTR(&display_fill_obj));
    tetracheilostoma_add_attribute(display, "setPixel", MP_OBJ_FROM_PTR(&display_set_pixel_obj));
    tetracheilostoma_add_attribute(display, "getPixel", MP_OBJ_FROM_PTR(&display_get_pixel_obj));
    tetracheilostoma_add_attribute(display, "drawFilledRectangle", MP_OBJ_FROM_PTR(&display_fill_rect_obj));
    tetracheilostoma_add_attribute(display, "drawLine", MP_OBJ_FROM_PTR(&display_line_obj));
    tetracheilostoma_add_attribute(display, "drawRectangle", MP_OBJ_FROM_PTR(&display_rect_obj));
    tetracheilostoma_add_attribute(display, "blit", MP_OBJ_FROM_PTR(&display_blit_obj));
    tetracheilostoma_add_attribute(display, "blitWithMask", MP_OBJ_FROM_PTR(&display_blit_mask_obj));
    tetracheilostoma_add_attribute(display, "drawSprite", MP_OBJ_FROM_PTR(&display_draw_sprite_obj));
    tetracheilostoma_add_attribute(display, "drawSpriteWithMask", MP_OBJ_FROM_PTR(&display_draw_sprite_mask_obj));
    tetracheilostoma_add_attribute(display, "drawText", MP_OBJ_FROM_PTR(&display_draw_text_obj));
    tetracheilostoma_add_attribute(display, "setFont", MP_OBJ_FROM_PTR(&display_set_font_obj));
    tetracheilostoma_add_attribute(display, "brightness", MP_OBJ_FROM_PTR(&display_brightness_obj));
    tetracheilostoma_add_attribute(display, "setFPS", MP_OBJ_FROM_PTR(&display_set_fps_obj));
    tetracheilostoma_add_attribute(display, "update", MP_OBJ_FROM_PTR(&display_update_obj));
    panel_buffer_qstr = qstr_from_str("buffer");
    panel_shading_qstr = qstr_from_str("shading");
    panel->buffer = mp_obj_new_bytearray_by_ref(THUMBY_FRAMEBUFFER_SIZE,
                                                config->framebuffer->pixels);
    panel->shading = mp_obj_new_bytearray_by_ref(THUMBY_FRAMEBUFFER_SIZE,
                                                 config->framebuffer->shading);
    tetracheilostoma_add_attribute(display, "display", MP_OBJ_FROM_PTR(panel));
    tetracheilostoma_add_attribute(thumby, "__version__", mp_obj_new_str("2.0", 3));
    tetracheilostoma_add_attribute(thumby, "display", display);
    tetracheilostoma_add_attribute(graphics, "display", display);
}

void tetracheilostoma_display_detach(void)
{
    active_config = NULL;
}
