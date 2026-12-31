// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "poly_gpio.h"
#include <string.h>

/* Jump the 22-bit linear feedback register in logarithmic time, including
 * when a frontend fast-forwards by a large amount between GPIO reads. */
static uint32_t noise_step(uint32_t x)
{
    return (x >> 1) | (((x ^ (x >> 21)) & 1u) << 21);
}
static uint32_t transform(const uint32_t matrix[22], uint32_t x)
{
    uint32_t result = 0;
    for (unsigned i = 0; i < 22; ++i) if (x & (1u << i)) result ^= matrix[i];
    return result;
}
static uint32_t noise_advance(uint32_t x, uint64_t steps)
{
    uint32_t matrix[22], squared[22];
    for (unsigned i = 0; i < 22; ++i) matrix[i] = noise_step(1u << i);
    while (steps) {
        if (steps & 1u) x = transform(matrix, x);
        steps >>= 1;
        if (!steps) break;
        for (unsigned i = 0; i < 22; ++i) squared[i] = transform(matrix, matrix[i]);
        memcpy(matrix, squared, sizeof(matrix));
    }
    return x;
}
static void transitions(tetracheilostoma_gpio_voice *voice, uint64_t count)
{
    if (!count) return;
    if (voice->noise_mode) {
        voice->noise = noise_advance(voice->noise, count);
        voice->high = (voice->noise & 1u) != 0;
    } else if (count & 1u) voice->high = !voice->high;
}
static void advance(tetracheilostoma_poly_gpio *model, uint64_t timestamp_ns)
{
    if (!model->anchored) { model->anchored = true; model->timestamp_ns = timestamp_ns; return; }
    if (timestamp_ns <= model->timestamp_ns) return;
    uint64_t elapsed = timestamp_ns - model->timestamp_ns;
    model->timestamp_ns = timestamp_ns;
    if (!model->enabled) return;
    for (unsigned i = 0; i < TETRACHEILOSTOMA_POLY_CHANNELS; ++i) {
        tetracheilostoma_gpio_voice *v = &model->voices[i];
        if (!v->configured || !v->count) continue;
        uint64_t seconds = elapsed / UINT64_C(1000000000);
        uint64_t part = (elapsed % UINT64_C(1000000000)) * v->hz + v->fractional;
        uint64_t ticks = seconds * v->hz + part / UINT64_C(1000000000);
        v->fractional = part % UINT64_C(1000000000);
        while (v->used) {
            uint64_t period = (uint64_t)v->count + 1;
            uint64_t remaining = period - v->phase;
            if (ticks < remaining) break;
            ticks -= remaining; v->phase = 0;
            transitions(v, 1);
            v->count = v->pending[v->read];
            v->read = (v->read + 1) % TETRACHEILOSTOMA_GPIO_FIFO;
            --v->used;
        }
        uint64_t period = (uint64_t)v->count + 1;
        uint64_t steps = ticks / period;
        ticks %= period;
        v->phase += ticks;
        if (v->phase >= period) { v->phase -= period; ++steps; }
        transitions(v, steps);
    }
}
void tetracheilostoma_poly_gpio_init(tetracheilostoma_poly_gpio *model)
{
    memset(model, 0, sizeof(*model));
    memset(model->pins, -1, sizeof(model->pins));
}
bool tetracheilostoma_poly_gpio_bind(tetracheilostoma_poly_gpio *model, unsigned channel, unsigned pin)
{
    if (!model || channel >= TETRACHEILOSTOMA_POLY_CHANNELS || pin >= TETRACHEILOSTOMA_GPIO_COUNT) return false;
    for (unsigned i = 0; i < TETRACHEILOSTOMA_GPIO_COUNT; ++i)
        if (model->pins[i] == (int8_t)channel) model->pins[i] = -1;
    model->pins[pin] = (int8_t)channel;
    return true;
}
void tetracheilostoma_poly_gpio_event(tetracheilostoma_poly_gpio *model, const tetracheilostoma_poly_event *event)
{
    advance(model, event->timestamp_ns);
    if (event->operation == TETRACHEILOSTOMA_POLY_RESET) {
        memset(model->voices, 0, sizeof(model->voices));
        memset(model->pins, -1, sizeof(model->pins));
        model->enabled = 0;
    } else if (event->operation == TETRACHEILOSTOMA_POLY_MIXER) {
        if (event->value <= TETRACHEILOSTOMA_POLY_CHANNELS) model->enabled = event->value;
    } else if (event->channel < TETRACHEILOSTOMA_POLY_CHANNELS) {
        tetracheilostoma_gpio_voice *v = &model->voices[event->channel];
        if (event->operation == TETRACHEILOSTOMA_POLY_CONFIGURE) {
            memset(v, 0, sizeof(*v));
            v->configured = true; v->noise_mode = event->value != 0; v->hz = event->tick_hz; v->noise = 1;
        } else if (event->operation == TETRACHEILOSTOMA_POLY_WRITE && v->configured) {
            if (!event->value) { v->count = 0; v->phase = v->fractional = 0; v->high = false; v->read = v->used = 0; }
            else if (!v->count) v->count = event->value;
            else if (v->used < TETRACHEILOSTOMA_GPIO_FIFO) v->pending[(v->read + v->used++) % TETRACHEILOSTOMA_GPIO_FIFO] = event->value;
            else v->pending[(v->read + v->used - 1) % TETRACHEILOSTOMA_GPIO_FIFO] = event->value;
        }
    }
}
bool tetracheilostoma_poly_gpio_sample(tetracheilostoma_poly_gpio *model, unsigned pin, uint64_t time_ns)
{
    if (!model || pin >= TETRACHEILOSTOMA_GPIO_COUNT) return false;
    advance(model, time_ns);
    int channel = model->pins[pin];
    return channel >= 0 && model->voices[channel].high;
}
