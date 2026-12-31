// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "poly_synth.h"
#include <limits.h>
#include <string.h>

bool tetracheilostoma_poly_init(tetracheilostoma_poly_synth *s, uint32_t sample_rate)
{
    if (!s || !sample_rate) return false;
    memset(s, 0, sizeof(*s));
    s->sample_rate = sample_rate;
    return true;
}

bool tetracheilostoma_poly_enqueue(tetracheilostoma_poly_synth *s, const tetracheilostoma_poly_event *e)
{
    uint64_t delta, frames, frame;
    size_t at;
    if (!s || !e || !s->sample_rate || s->count == TETRACHEILOSTOMA_POLY_QUEUE ||
        e->operation < TETRACHEILOSTOMA_POLY_RESET || e->operation > TETRACHEILOSTOMA_POLY_MIXER ||
        ((e->operation == TETRACHEILOSTOMA_POLY_CONFIGURE || e->operation == TETRACHEILOSTOMA_POLY_WRITE) && e->channel >= TETRACHEILOSTOMA_POLY_CHANNELS) ||
        (e->operation == TETRACHEILOSTOMA_POLY_CONFIGURE && (e->value > 1 || e->tick_hz == 0 || e->tick_hz > 50000000)) ||
        (e->operation == TETRACHEILOSTOMA_POLY_MIXER && e->value > TETRACHEILOSTOMA_POLY_CHANNELS)) return false;
    if (!s->anchored) { s->anchor_ns = e->timestamp_ns; s->anchor_frame = s->frames; s->anchored = true; }
    delta = e->timestamp_ns > s->anchor_ns ? e->timestamp_ns - s->anchor_ns : 0;
    if (delta / UINT64_C(1000000000) > UINT64_MAX / s->sample_rate) return false;
    frames = (delta / UINT64_C(1000000000)) * s->sample_rate +
             (delta % UINT64_C(1000000000)) * s->sample_rate / UINT64_C(1000000000);
    if (frames > UINT64_MAX - s->anchor_frame) return false;
    frame = s->anchor_frame + frames;
    if (frame < s->frames) frame = s->frames;
    if (s->count) {
        size_t last = (s->read + s->count - 1) % TETRACHEILOSTOMA_POLY_QUEUE;
        if (frame < s->queue[last].frame) frame = s->queue[last].frame;
    }
    at = (s->read + s->count++) % TETRACHEILOSTOMA_POLY_QUEUE;
    s->queue[at] = (tetracheilostoma_poly_queued){ frame, *e };
    return true;
}

static void apply(tetracheilostoma_poly_synth *s, const tetracheilostoma_poly_event *e)
{
    tetracheilostoma_poly_voice *v;
    if (e->operation == TETRACHEILOSTOMA_POLY_RESET) {
        memset(s->voices, 0, sizeof(s->voices));
        s->enabled = 0;
    } else if (e->operation == TETRACHEILOSTOMA_POLY_MIXER) {
        s->enabled = e->value;
    } else {
        v = &s->voices[e->channel];
        if (e->operation == TETRACHEILOSTOMA_POLY_CONFIGURE) {
            memset(v, 0, sizeof(*v));
            v->configured = true; v->noise_mode = e->value != 0;
            v->tick_hz = e->tick_hz; v->noise = 1;
        } else if (v->configured) {
            if (e->value == 0) {
                v->count = 0; v->phase = 0; v->high = false; v->read = v->used = 0;
            } else if (v->count == 0) {
                v->count = e->value;
            } else if (v->used < TETRACHEILOSTOMA_POLY_FIFO) {
                v->pending[(v->read + v->used++) % TETRACHEILOSTOMA_POLY_FIFO] = e->value;
            } else {
                /* Keep the newest write if the approximated FIFO is full. */
                v->pending[(v->read + v->used - 1) % TETRACHEILOSTOMA_POLY_FIFO] = e->value;
            }
        }
    }
}

static int16_t clamp_sample(int32_t x)
{
    return x > INT16_MAX ? INT16_MAX : x < INT16_MIN ? INT16_MIN : (int16_t)x;
}

void tetracheilostoma_poly_render(tetracheilostoma_poly_synth *s, int16_t *samples, size_t frames)
{
    if (!s || !samples || !s->sample_rate) return;
    if (!s->anchored) return;
    if (!s->count && !s->enabled) { s->frames += frames; return; }
    for (size_t i = 0; i < frames; ++i, ++s->frames) {
        while (s->count && s->queue[s->read].frame <= s->frames) {
            apply(s, &s->queue[s->read].event);
            s->read = (s->read + 1) % TETRACHEILOSTOMA_POLY_QUEUE;
            --s->count;
        }
        int32_t mixed = 0;
        if (s->enabled) for (unsigned j = 0; j < TETRACHEILOSTOMA_POLY_CHANNELS; ++j) {
            tetracheilostoma_poly_voice *v = &s->voices[j];
            if (!v->configured || !v->count) continue;
            if (j < s->enabled) mixed += v->high ? 8192 : -8192;
            v->phase += v->tick_hz;
            uint64_t period = ((uint64_t)v->count + 1) * s->sample_rate;
            while (v->phase >= period) {
                v->phase -= period;
                if (v->noise_mode) {
                    uint32_t bit = (v->noise ^ (v->noise >> 21)) & 1u;
                    v->noise = ((v->noise >> 1) | (bit << 21)) & UINT32_C(0x3fffff);
                    v->high = (v->noise & 1u) != 0;
                } else v->high = !v->high;
                if (v->used) {
                    v->count = v->pending[v->read];
                    v->read = (v->read + 1) % TETRACHEILOSTOMA_POLY_FIFO;
                    --v->used;
                    period = ((uint64_t)v->count + 1) * s->sample_rate;
                }
            }
        }
        if (s->enabled) mixed /= (int32_t)s->enabled;
        samples[i * 2] = clamp_sample((int32_t)samples[i * 2] + mixed);
        samples[i * 2 + 1] = clamp_sample((int32_t)samples[i * 2 + 1] + mixed);
    }
}
