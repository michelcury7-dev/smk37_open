/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Electric-piano layer implementation. This file is INCLUDED by app/midi_router.c (never compiled on
 * its own) so that Build.ps1's size-optimised, non-LTO build of that unit also applies to it. */
#include "ep_layer.h"
#include "ep_mk1.h"
#include <stddef.h>

#ifdef FM1_HOST_TEST
#include <stdatomic.h>
#define EP_WORD _Atomic(unsigned)
#define EP_BARRIER() atomic_thread_fence(memory_order_seq_cst)
#define EP_TICKS() 0U
#else
#include "fm1_audio.h"
#define EP_WORD volatile unsigned
#define EP_BARRIER() __asm__ volatile("csync" ::: "memory")
#define EP_TICKS() (FM1_AUDIO_TIMER_COUNT)
#endif

/* Output level of the layer relative to Q23 full scale. The core peaks near 0.37 for one hard note. */
#ifndef EP_LAYER_GAIN
#define EP_LAYER_GAIN 1.0f
#endif
#define EP_RING 64U                   /* events per producer; power of two */
#define EP_EVENTS_PER_BLOCK 32U       /* bounded work per audio block */

/* One single-producer/single-consumer ring per producing task: the control task (local keys)
 * and the MIDI routing task never share a ring. */
struct ep_ring { EP_WORD read, write, lost; uint32_t ev[EP_RING]; };
static struct ep_ring ep_rings[2];
static unsigned ep_lost_seen[2];
static uint8_t ep_release_after[2];   /* an event was dropped: release everything once the queue is empty */

static ep_mk1_t ep_engine;
static ep_mk1_params_t ep_params;
static volatile uint8_t ep_channel = EP_LAYER_CHANNEL;
static volatile uint8_t ep_ready;
static volatile unsigned ep_panic_request;   /* set from any task, cleared by the audio interrupt */
static float ep_mono[FM1_BLOCK_FRAMES];
static struct ep_layer_stats ep_stats;

#ifndef FM1_HOST_TEST
static inline __attribute__((always_inline)) uint32_t ep_elapsed(uint32_t start, uint32_t end)
{ return end >= start ? end - start : end + FM1_AUDIO_TIMER_PERIOD + 1U - start; }
#endif

void ep_layer_init(void)
{
    unsigned i;
    ep_ready = 0; ep_panic_request = 0;
    ep_mk1_init(&ep_engine, (float)FM1_SAMPLE_RATE);
    ep_params = ep_engine.p;
    ep_params.tremolo_on = 0;                    /* off until CC 81 turns it on */
    ep_mk1_set_params(&ep_engine, &ep_params);
    for (i = 0; i < 2; ++i) { ep_rings[i].read = ep_rings[i].write = ep_rings[i].lost = 0; ep_lost_seen[i] = 0; ep_release_after[i] = 0; }
    ep_stats = (struct ep_layer_stats){0};
    EP_BARRIER();
    ep_ready = 1;
}
void ep_layer_set_channel(unsigned c) { ep_channel = (uint8_t)(c > 16U ? 16U : c); }
unsigned ep_layer_channel(void) { return ep_channel; }
const ep_mk1_params_t *ep_layer_params(void) { return &ep_params; }

static int ep_push(unsigned producer, uint32_t event)
{
    struct ep_ring *r = &ep_rings[producer];
    unsigned w = r->write, next = (w + 1U) & (EP_RING - 1U);
    if (next == r->read) { r->lost = r->lost + 1U; return 0; }
    r->ev[w] = event;
    EP_BARRIER();
    r->write = next;
    return 1;
}

int ep_layer_claim(unsigned producer, const uint8_t *m, size_t n)
{
    unsigned status, type;
    if (!ep_ready || ep_channel > 15U || producer > 1U || !m || n < 1U || n > 3U) return 0;
    status = m[0];
    if (status < 0x80U || status >= 0xf0U || (status & 15U) != ep_channel) return 0;
    type = status & 0xf0U;
    /* Notes and controllers drive the layer; anything else on its channel
     * (pitch bend, aftertouch, program change) is swallowed, not sent on. */
    if (n == 3U && (type == 0x80U || type == 0x90U || type == 0xb0U))
        (void)ep_push(producer, (uint32_t)m[0] | ((uint32_t)m[1] << 8) | ((uint32_t)m[2] << 16));
    return 1;
}
void ep_layer_panic(void)
{
    /* A single word written from any task; the audio interrupt acts on it, so no ring is shared. */
    if (ep_ready) ep_panic_request = 1;
}
void ep_layer_stats_read(struct ep_layer_stats *s) { if (s) *s = ep_stats; }

/* ---- audio interrupt side --------------------------------------------- */
/* Controller table: value = lo + span*x (linear) or lo * 2^(span*x) (log), x = cc/127. */
struct ep_cc_row { uint8_t cc, log; uint16_t offset; float lo, span; };
#define EP_ROW(cc, log, field, lo, span) {cc, log, (uint16_t)offsetof(ep_mk1_params_t, field), lo, span}
static const struct ep_cc_row ep_cc_rows[] = {
    EP_ROW(70, 1, bar_decay_q,    50.0f,  5.321928f),   /* 50..2000      */
    EP_ROW(71, 0, bar_db,        -40.0f, 40.0f),
    EP_ROW(72, 0, tine_db,       -50.0f, 40.0f),
    EP_ROW(73, 1, tine_decay_q,   50.0f,  5.321928f),
    EP_ROW(74, 0, pick_gain_db,    0.0f, 30.0f),
    EP_ROW(75, 0, pick_sym_db,     0.0f, 30.0f),
    EP_ROW(76, 0, buzz_db,       -40.0f, 40.0f),
    EP_ROW(77, 1, pick_lpf_hz,   200.0f,  5.321928f),   /* 200..8000 Hz  */
    EP_ROW(78, 0, pick_attack_db,-20.0f, 32.0f),
    EP_ROW(79, 0, hammer_db,     -50.0f, 40.0f),
    EP_ROW(80, 1, bar_release_q,   2.0f,  6.643856f),   /* 2..200        */
};

static FM1_AUDIO_CODE void ep_control_change(unsigned cc, unsigned v)
{
    float x = (float)v * (1.0f / 127.0f);
    unsigned i;
    switch (cc) {
    case 64:  ep_mk1_sustain(&ep_engine, v >= 64U); return;
    case 85:  ep_mk1_set_voice_limit(&ep_engine, v < 1U ? 1U : (v > EP_MK1_VOICES ? EP_MK1_VOICES : v)); return;
    case 120: ep_mk1_all_off(&ep_engine); return;
    case 121: ep_mk1_sustain(&ep_engine, 0); return;
    case 123: ep_mk1_release_all(&ep_engine); return;
    case 81:  ep_params.tremolo_on = v ? 1 : 0; ep_params.tremolo_db = -30.0f + 27.0f * x; break;
    default:
        for (i = 0; i < sizeof ep_cc_rows / sizeof ep_cc_rows[0]; ++i) {
            const struct ep_cc_row *r = &ep_cc_rows[i];
            if (r->cc == cc) {
                *(float *)((uint8_t *)&ep_params + r->offset) = r->log ? r->lo * ep_mk1_exp2(r->span * x) : r->lo + r->span * x;
                goto apply;
            }
        }
        return;
    }
apply:
    ep_mk1_set_params(&ep_engine, &ep_params);
}

static FM1_AUDIO_CODE void ep_apply(uint32_t ev)
{
    unsigned status = ev & 0xffU, d1 = (ev >> 8) & 0x7fU, d2 = (ev >> 16) & 0x7fU;
    switch (status & 0xf0U) {
    case 0x90: if (d2) { ep_mk1_note_on(&ep_engine, d1, d2); break; }   /* velocity 0 = note off */
               /* fall through */
    case 0x80: ep_mk1_note_off(&ep_engine, d1); break;
    case 0xb0: ep_control_change(d1, d2); break;
    default: break;
    }
}

static FM1_AUDIO_CODE void ep_drain(unsigned index)
{
    struct ep_ring *r = &ep_rings[index];
    unsigned rd = r->read, wr = r->write, budget = EP_EVENTS_PER_BLOCK;
    EP_BARRIER();
    if (r->lost != ep_lost_seen[index]) {        /* an event was dropped: do not risk a stuck note */
        ep_lost_seen[index] = r->lost; ep_stats.lost++; ep_release_after[index] = 1;
    }
    while (rd != wr && budget--) { ep_apply(r->ev[rd]); rd = (rd + 1U) & (EP_RING - 1U); ep_stats.events++; }
    EP_BARRIER();
    r->read = rd;
    /* Release only after the queued events were applied, so their notes are released too. */
    if (ep_release_after[index] && rd == wr) { ep_release_after[index] = 0; ep_mk1_release_all(&ep_engine); }
}

FM1_AUDIO_CODE void ep_layer_render_add(int32_t *output)
{
    unsigned i, active;
#ifndef FM1_HOST_TEST
    uint32_t t0 = EP_TICKS();
#endif
    if (!ep_ready || !output) return;
    if (ep_panic_request) { ep_panic_request = 0; ep_mk1_release_all(&ep_engine); ep_mk1_sustain(&ep_engine, 0); }
    ep_drain(0); ep_drain(1);
    active = ep_mk1_active_voices(&ep_engine);
    if (active) {
        for (i = 0; i < FM1_BLOCK_FRAMES; ++i) ep_mono[i] = 0.0f;
        ep_mk1_render(&ep_engine, ep_mono, FM1_BLOCK_FRAMES);
        for (i = 0; i < FM1_BLOCK_FRAMES; ++i) {
            float s = ep_mono[i] * EP_LAYER_GAIN;
            int32_t q;
            if (s > 1.0f) s = 1.0f; else if (s < -1.0f) s = -1.0f;
            q = (int32_t)(s * 8388607.0f);
            output[2U * i] += q;                 /* the engine's Q23 interleaved L/R block */
            output[2U * i + 1U] += q;
        }
    }
    ++ep_stats.blocks;
    if (active > ep_stats.voices_peak) ep_stats.voices_peak = active;
#ifndef FM1_HOST_TEST
    { uint32_t used = ep_elapsed(t0, EP_TICKS()); if (active && used > ep_stats.render_ticks_peak) ep_stats.render_ticks_peak = used; }
#endif
}
