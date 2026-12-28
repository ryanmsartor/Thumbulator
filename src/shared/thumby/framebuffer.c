// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "framebuffer.h"

#include <stddef.h>
#include <string.h>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

bool thumby_framebuffer_fill(thumby_framebuffer *buffer, int color)
{
    if (buffer == NULL) return false;
    if (color < THUMBY_COLOR_BLACK || color > THUMBY_COLOR_LIGHTGRAY) return true;
    memset(buffer->pixels, (color & 1) != 0 ? 0xff : 0, sizeof(buffer->pixels));
    memset(buffer->shading, (color & 2) != 0 ? 0xff : 0, sizeof(buffer->shading));
    return true;
}

bool thumby_framebuffer_set(thumby_framebuffer *buffer, int x, int y, int color)
{
    uint8_t *pixel, *shade;
    uint8_t mask;
    if (buffer == NULL) return false;
    if (x < 0 || x >= THUMBY_WIDTH || y < 0 || y >= THUMBY_HEIGHT ||
        color < THUMBY_COLOR_BLACK || color > THUMBY_COLOR_LIGHTGRAY) return true;
    pixel = &buffer->pixels[(y / 8) * THUMBY_WIDTH + x];
    shade = &buffer->shading[(y / 8) * THUMBY_WIDTH + x];
    mask = (uint8_t)(1u << (y % 8));
    if ((color & 1) != 0) *pixel |= mask;
    else *pixel &= (uint8_t)~mask;
    if ((color & 2) != 0) *shade |= mask;
    else *shade &= (uint8_t)~mask;
    return true;
}

bool thumby_framebuffer_get(const thumby_framebuffer *buffer, int x, int y, int *color)
{
    if (buffer == NULL || color == NULL) return false;
    if (x < 0 || x >= THUMBY_WIDTH || y < 0 || y >= THUMBY_HEIGHT) {
        *color = 0;
    } else {
        size_t offset = (size_t)(y / 8) * THUMBY_WIDTH + (size_t)x;
        unsigned mask = 1u << (y % 8);
        *color = ((buffer->pixels[offset] & mask) != 0 ? 1 : 0) |
                 ((buffer->shading[offset] & mask) != 0 ? 2 : 0);
    }
    return true;
}

bool thumby_framebuffer_fill_rect(thumby_framebuffer *buffer, int x, int y, int width, int height, int color)
{
    int64_t left = x, top = y;
    int64_t right = left + width, bottom = top + height;
    int64_t px, py;
    if (buffer == NULL) return false;
    if (width <= 0 || height <= 0 || color < THUMBY_COLOR_BLACK || color > THUMBY_COLOR_LIGHTGRAY)
        return true;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
    if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
    for (py = top; py < bottom; ++py) {
        for (px = left; px < right; ++px) {
            thumby_framebuffer_set(buffer, (int)px, (int)py, color);
        }
    }
    return true;
}

static void draw_line(thumby_framebuffer *buffer, int64_t x1, int64_t y1, int64_t x2, int64_t y2, int color)
{
    if (x1 == x2 || y1 == y2) {
        int64_t start, end, i;
        uint8_t pixel_bits, shade_bits;
        if (y1 == y2) {
            uint8_t mask;
            size_t row;
            if (y1 < 0 || y1 >= THUMBY_HEIGHT) return;
            start = x1 < x2 ? x1 : x2;
            end = x1 < x2 ? x2 : x1;
            if (start < 0) start = 0;
            if (end >= THUMBY_WIDTH) end = THUMBY_WIDTH - 1;
            mask = (uint8_t)(1u << (y1 & 7));
            pixel_bits = (color & 1) ? mask : 0;
            shade_bits = (color & 2) ? mask : 0;
            row = (size_t)(y1 / 8) * THUMBY_WIDTH;
            for (i = start; i <= end; ++i) {
                size_t offset = row + (size_t)i;
                buffer->pixels[offset] = (buffer->pixels[offset] & (uint8_t)~mask) | pixel_bits;
                buffer->shading[offset] = (buffer->shading[offset] & (uint8_t)~mask) | shade_bits;
            }
        } else {
            if (x1 < 0 || x1 >= THUMBY_WIDTH) return;
            start = y1 < y2 ? y1 : y2;
            end = y1 < y2 ? y2 : y1;
            if (start < 0) start = 0;
            if (end >= THUMBY_HEIGHT) end = THUMBY_HEIGHT - 1;
            if (start > end) return;
            for (i = start / 8; i <= end / 8; ++i) {
                unsigned first = i == start / 8 ? (unsigned)(start & 7) : 0;
                unsigned last = i == end / 8 ? (unsigned)(end & 7) : 7;
                uint8_t mask = (uint8_t)((0xffu << first) & (0xffu >> (7 - last)));
                size_t offset = (size_t)i * THUMBY_WIDTH + (size_t)x1;
                pixel_bits = (color & 1) ? mask : 0;
                shade_bits = (color & 2) ? mask : 0;
                buffer->pixels[offset] = (buffer->pixels[offset] & (uint8_t)~mask) | pixel_bits;
                buffer->shading[offset] = (buffer->shading[offset] & (uint8_t)~mask) | shade_bits;
            }
        }
        return;
    }
    uint64_t dx = (uint64_t)(x1 < x2 ? x2 - x1 : x1 - x2);
    uint64_t dy = (uint64_t)(y1 < y2 ? y2 - y1 : y1 - y2);
    bool steep = dy > dx;
    int64_t direction, minor_direction, first, last, limit, i;
    if (steep) {
        int64_t swap = x1; x1 = y1; y1 = swap;
        swap = x2; x2 = y2; y2 = swap;
        { uint64_t distance = dx; dx = dy; dy = distance; }
    }
    direction = x1 < x2 ? 1 : -1;
    minor_direction = y1 < y2 ? 1 : -1;
    limit = steep ? THUMBY_HEIGHT : THUMBY_WIDTH;
    /* Limit the major-axis steps without restarting the line's error phase. */
    first = direction > 0 ? -x1 : x1 - (limit - 1);
    last = direction > 0 ? limit - 1 - x1 : x1;
    if (first < 0) first = 0;
    if (last > (int64_t)dx) last = (int64_t)dx;
    for (i = first; i <= last; ++i) {
        int64_t major = x1 + direction * i;
        int64_t minor = y1 + minor_direction *
                        (int64_t)(dx == 0 ? 0 : ((uint64_t)i * dy + dx / 2) / dx);
        if (minor >= 0 && minor < (steep ? THUMBY_WIDTH : THUMBY_HEIGHT)) {
            if (steep) thumby_framebuffer_set(buffer, (int)minor, (int)major, color);
            else thumby_framebuffer_set(buffer, (int)major, (int)minor, color);
        }
    }
}

bool thumby_framebuffer_line(thumby_framebuffer *buffer, int x1, int y1, int x2, int y2, int color)
{
    if (buffer == NULL) return false;
    if (color >= THUMBY_COLOR_BLACK && color <= THUMBY_COLOR_LIGHTGRAY)
        draw_line(buffer, x1, y1, x2, y2, color);
    return true;
}

bool thumby_framebuffer_rect(thumby_framebuffer *buffer, int x, int y, int width, int height, int color)
{
    int64_t right = (int64_t)x + width - 1;
    int64_t bottom = (int64_t)y + height - 1;
    if (buffer == NULL) return false;
    if (color >= THUMBY_COLOR_BLACK && color <= THUMBY_COLOR_LIGHTGRAY) {
        draw_line(buffer, x, y, right, y, color);
        draw_line(buffer, right, y, right, bottom, color);
        draw_line(buffer, x, y, x, bottom, color);
        draw_line(buffer, x, bottom, right, bottom, color);
    }
    return true;
}

static bool blit(thumby_framebuffer *buffer, const uint8_t *bitmap, size_t length,
                 const uint8_t *mask, size_t mask_length, bool masked,
                 int x, int y, int width, int height, int key, bool mirror_x, bool mirror_y)
{
    int64_t left = x, top = y, right = left + width, bottom = top + height;
    int64_t px, py;
    size_t pages;
    if (buffer == NULL || width < 0 || height < 0) return false;
    if (width == 0 || height == 0) return true;
    pages = ((size_t)height + 7u) / 8u;
    if (bitmap == NULL || (size_t)width > SIZE_MAX / pages || length < (size_t)width * pages ||
        (masked && (mask == NULL || mask_length < (size_t)width * pages)))
        return false;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
    if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
    for (py = top; py < bottom; ++py) {
        for (px = left; px < right; ++px) {
            size_t sx = (size_t)(px - x), sy = (size_t)(py - y);
            size_t offset;
            int color;
            if (mirror_x) sx = (size_t)width - 1 - sx;
            if (mirror_y) sy = (size_t)height - 1 - sy;
            offset = (sy / 8u) * (size_t)width + sx;
            color = (bitmap[offset] >> (sy % 8u)) & 1u;
            if (masked ? ((mask[offset] >> (sy % 8u)) & 1u) != 0 : color != key)
                thumby_framebuffer_set(buffer, (int)px, (int)py, color);
        }
    }
    return true;
}

bool thumby_framebuffer_blit(thumby_framebuffer *buffer, const uint8_t *bitmap, size_t length,
                             int x, int y, int width, int height, int key, bool mirror_x, bool mirror_y)
{
    return blit(buffer, bitmap, length, NULL, 0, false, x, y, width, height, key, mirror_x, mirror_y);
}

bool thumby_framebuffer_blit_mask(thumby_framebuffer *buffer, const uint8_t *bitmap, size_t length,
                                  const uint8_t *mask, size_t mask_length,
                                  int x, int y, int width, int height, bool mirror_x, bool mirror_y)
{
    return blit(buffer, bitmap, length, mask, mask_length, true, x, y, width, height, 0, mirror_x, mirror_y);
}

bool thumby_framebuffer_text(thumby_framebuffer *buffer, const uint8_t *font, size_t font_length,
                             int width, int height, int spacing, const uint8_t *text, size_t text_length,
                             int x, int y, int color)
{
    int64_t position = x, step = (int64_t)width + spacing;
    size_t i;
    if (buffer == NULL || font == NULL || width <= 0 || height <= 0 || height > 8 ||
        color < THUMBY_COLOR_BLACK || color > THUMBY_COLOR_LIGHTGRAY ||
        font_length == 0 || font_length % (size_t)width != 0 ||
        (text == NULL && text_length != 0)) return false;
    for (i = 0; i < text_length && text[i] != 0; ++i) {
        int64_t px, py;
        size_t glyph;
        if (text[i] >= 32 && (glyph = (size_t)text[i] - 32) < font_length / (size_t)width &&
            position > -(int64_t)width && position < THUMBY_WIDTH &&
            (int64_t)y + height > 0 && y < THUMBY_HEIGHT) {
            int64_t left = position < 0 ? 0 : position;
            int64_t right = position + width;
            int64_t top = y < 0 ? 0 : y;
            int64_t bottom = (int64_t)y + height;
            if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
            if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
            for (py = top; py < bottom; ++py)
                for (px = left; px < right; ++px)
                    if ((font[glyph * (size_t)width + (size_t)(px - position)] >> (py - y)) & 1u)
                        thumby_framebuffer_set(buffer, (int)px, (int)py, color);
        }
        if (step > 0 && position > INT64_MAX - step) position = INT64_MAX;
        else if (step < 0 && position < INT64_MIN - step) position = INT64_MIN;
        else position += step;
    }
    return true;
}

bool thumby_framebuffer_xrgb8888(const thumby_framebuffer *buffer, uint32_t *output,
                                 size_t pitch, size_t capacity)
{
    size_t x, y;
    if (buffer == NULL || output == NULL || pitch < THUMBY_WIDTH ||
        pitch > (SIZE_MAX - THUMBY_WIDTH) / (THUMBY_HEIGHT - 1) ||
        capacity < pitch * (THUMBY_HEIGHT - 1) + THUMBY_WIDTH) return false;
    for (y = 0; y < THUMBY_HEIGHT; ++y) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        int8x8_t shift = vdup_n_s8(-(int8_t)(y & 7u));
        const uint8x8_t mask = vdup_n_u8(1);
        const uint8x8_t intensity_lut = { 0, 255, 85, 170, 0, 0, 0, 0 };
        for (x = 0; x < THUMBY_WIDTH; x += 8) {
            size_t source = (y / 8) * THUMBY_WIDTH + x;
            uint8x8_t pixels = vand_u8(vshl_u8(vld1_u8(buffer->pixels + source), shift), mask);
            uint8x8_t shading = vand_u8(vshl_u8(vld1_u8(buffer->shading + source), shift), mask);
            uint8x8_t indices = vorr_u8(pixels, vshl_n_u8(shading, 1));
            uint8x8_t intensity = vtbl1_u8(intensity_lut, indices);
            uint16x8_t wide16 = vmovl_u8(intensity);
            uint32x4_t low = vmulq_n_u32(vmovl_u16(vget_low_u16(wide16)), UINT32_C(0x00010101));
            uint32x4_t high = vmulq_n_u32(vmovl_u16(vget_high_u16(wide16)), UINT32_C(0x00010101));
            vst1q_u32(output + y * pitch + x, low);
            vst1q_u32(output + y * pitch + x + 4, high);
        }
#else
        for (x = 0; x < THUMBY_WIDTH; ++x) {
            size_t offset = (y / 8) * THUMBY_WIDTH + x;
            uint8_t mask = (uint8_t)(1u << (y % 8));
            unsigned color = ((buffer->pixels[offset] & mask) != 0 ? 1u : 0u) |
                             ((buffer->shading[offset] & mask) != 0 ? 2u : 0u);
            static const uint8_t intensity[4] = { 0, 255, 85, 170 };
            uint32_t value = intensity[color];
            output[y * pitch + x] = value * UINT32_C(0x00010101);
        }
#endif
    }
    return true;
}
