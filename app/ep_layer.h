/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Electric-piano layer for SMK37 OPEN.
 *
 * The sound engine of the stock SDK is a sealed binary, so a new sound source
 * cannot be added to it. This layer lives entirely in the APP: it takes the MIDI
 * notes of ONE channel before they reach the sealed engine, renders its own
 * 44.1 kHz voices inside the audio interrupt, and adds them to the block that
 * fm1_output_mix() finishes (master gain, USB, Bluetooth). */
#ifndef EP_LAYER_H
#define EP_LAYER_H
#include "fm1.h"

/* MIDI channel taken by the layer: 0..15 = channel 1..16, 16 = layer off. */
#ifndef EP_LAYER_CHANNEL
#define EP_LAYER_CHANNEL 0            /* channel 1 (KEY and track 1 by default) */
#endif

/* Control CC numbers on that channel (value 0..127):
 *   70 bar decay   71 bar level   72 tine level   73 tine decay
 *   74 pickup gain 75 symmetry    76 buzz          77 pickup low-pass
 *   78 pickup atk  79 hammer      80 bar release   81 tremolo (0 = off)
 *   85 polyphony limit (1..max)
 *   64 sustain, 120 all sound off, 121 reset controllers, 123 all notes off */

void ep_layer_init(void);                        /* control task, before audio uses the layer */
/* Message filter. producer 0 = control task (local keys), 1 = MIDI routing task.
 * Returns 1 when the message belongs to the layer (do not pass it to the engine). */
int ep_layer_claim(unsigned producer, const uint8_t *message, size_t bytes);
void ep_layer_panic(void);                       /* any context: queue note-off for everything */
void ep_layer_set_channel(unsigned channel);     /* 0..15, or 16 = off */
unsigned ep_layer_channel(void);
/* Audio interrupt only: add this layer's block to output (FM1_BLOCK_WORDS Q23). */
FM1_AUDIO_CODE void ep_layer_render_add(int32_t *output);

/* Current controller-derived settings (diagnostics and tests). */
#include "ep_mk1.h"
const ep_mk1_params_t *ep_layer_params(void);

struct ep_layer_stats { uint32_t blocks, events, lost, voices_peak, render_ticks_peak; };
void ep_layer_stats_read(struct ep_layer_stats *s);   /* control task; ticks = audio timer ticks */
#endif
