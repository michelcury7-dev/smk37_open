/*
 * mk1-rhodes: electric piano voice engine (DSP core), v2
 *
 * C implementation of the signal path of EP-MK1 v2.3 by Miguel "Mike" Moreno
 * (https://github.com/MikeMorenoDSP/EP-MK1, BSD-style licence declared by the
 * author). The structure and default values come from reading EP-MK1.pd and
 * EP-MK1.txt: half-sine hammer, constant-skirt resonators, high-passed hammer
 * into two tine resonators, pickup chain (LPF -> tanh -> asymmetric
 * exponential shaper -> buzz term -> HPF), master tanh, optional tremolo.
 *
 * Portable C99, no heap. Control calls (note_on/off, set_params) use libm.
 * The host firmware must serialise control calls against ep_mk1_render().
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef EP_MK1_H
#define EP_MK1_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#ifndef FM1_HOST_TEST
#define EP_MK1_RAM_CODE          /* audio-path code must live in RAM (see SDK fm1.h) */
#endif
#ifndef EP_MK1_VOICES
#define EP_MK1_VOICES 6          /* unmeasured on hardware: raise to 8 if the audio budget allows */
#endif

/* Firmware builds define EP_MK1_RAM_CODE so everything reachable from the audio
 * interrupt lives in .volatile_ram_code (flash may be busy during writes). */
#ifdef EP_MK1_RAM_CODE
#define EP_MK1_CODE __attribute__((section(".volatile_ram_code")))
#else
#define EP_MK1_CODE
#endif

/* Names and defaults follow the original plugin's parameter list. */
typedef struct {
    float hammer_db;      /* Hammer Level        dB   default -30 */
    float bar_db;         /* Tone Bar Level      dB   default  -6 */
    float tine_db;        /* Tine Level          dB   default -30 */
    float tine_send_db;   /* Tine Pick Send      dB   default -21 */
    float noteoff_db;     /* Noteoff Level       dB   default -36 */
    float pick_gain_db;   /* Pickup Gain         dB   default  15 */
    float pick_attack_db; /* Pickup Attack       dB   default   3 */
    float pick_level_db;  /* Pickup Level        dB   default  -6 */
    float pick_sym_db;    /* Pickup Symmetry     dB   default  15 */
    float buzz_db;        /* Buzz Level          dB   default  -9 */
    float buzz_phase;     /* Buzz Phase  -1..1 (original param 0..1 -> 2x-1)   default 1 */
    float bar_decay_q;    /* Tone Bar Decay      Q    default 1000 */
    float bar_release_q;  /* Tone Bar Release    Q    default   10 */
    float tine_decay_q;   /* Tine Decay          Q    default  500 */
    float tine_hpf_hz;    /* Tine HPF            Hz   default 2000 */
    float pick_lpf_hz;    /* Pickup LPF          Hz   default 1000 */
    float tine_ratio1;    /* Tine Ratio 1             default    7 */
    float tine_ratio2;    /* Tine Ratio 2             default   20 */
    float master_db;      /* Master Level        dB   default    0 */
    float base_hz;        /* Base Frequency (MIDI note 69)   default 440 */
    float plugin_ratio;   /* default 1.0884 (matches the recordings of the real plugin).
                           * 1.0 = model as designed (all Hz values true Hz).
                           * 1.0884 = behaviour of the original plugin when the host
                           * runs at 48 kHz but the patch computed its filters for
                           * 44.1 kHz: hammer length and the fixed-Hz cutoffs
                           * (pickup LPF, tine HPF) are scaled by this factor.
                           * Use with base_hz = 405*1.0884 to reproduce those recordings. */
    uint8_t tremolo_on;   /* Tremolo On/Off           default    1 */
    float tremolo_hz;     /* Tremolo Rate        Hz   default    3 */
    float tremolo_db;     /* Tremolo Depth       dB   default   -9 */
} ep_mk1_params_t;

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } ep_bq_t;
typedef struct { float s1, s2, k, amp; uint32_t delay, left; } ep_pulse_t;

typedef struct {
    uint8_t  active, released, held;   /* held: key up while sustain pedal down */
    uint8_t  note;
    uint32_t age, quiet;
    float    f0, vamp, T;
    ep_pulse_t ham, off;               /* hammer and note-off half-sine pulses */
    ep_bq_t  bar, tin1, tin2, hp_tine, lp_pick, hp_pick;
} ep_mk1_voice_t;

typedef struct {
    float            fs;
    ep_mk1_params_t  p;
    /* linear gains derived from p */
    float g_ham, g_bar, g_tin, g_snd, g_off, g_pgan, g_patk, g_plvl, g_sym,
          g_sym_inv, g_buz, g_master, g_tre_depth;
    ep_mk1_voice_t   v[EP_MK1_VOICES];
    uint32_t         clock;
    uint8_t          sustain, max_voices;
    float            tre_phase;
} ep_mk1_t;

void ep_mk1_defaults(ep_mk1_params_t *p);
void ep_mk1_init(ep_mk1_t *e, float sample_rate);
EP_MK1_CODE void ep_mk1_set_params(ep_mk1_t *e, const ep_mk1_params_t *p); /* next note-ons / next block */
EP_MK1_CODE void ep_mk1_note_on(ep_mk1_t *e, unsigned note, unsigned velocity /*1..127*/);
EP_MK1_CODE void ep_mk1_note_off(ep_mk1_t *e, unsigned note);
EP_MK1_CODE void ep_mk1_sustain(ep_mk1_t *e, unsigned on);
EP_MK1_CODE void ep_mk1_all_off(ep_mk1_t *e);
EP_MK1_CODE void ep_mk1_release_all(ep_mk1_t *e);   /* note-off for every sounding voice */
/* Mono render; ADDS into out. Applies master tanh and optional tremolo. */
EP_MK1_CODE void ep_mk1_render(ep_mk1_t *e, float *out, unsigned frames);
/* Same but WITHOUT tremolo/master tanh: raw voice sum (used by tests). */
EP_MK1_CODE void ep_mk1_render_raw(ep_mk1_t *e, float *out, unsigned frames);
EP_MK1_CODE unsigned ep_mk1_active_voices(const ep_mk1_t *e);
EP_MK1_CODE void ep_mk1_set_voice_limit(ep_mk1_t *e, unsigned n);  /* 1..EP_MK1_VOICES, takes effect on next note */
EP_MK1_CODE float ep_mk1_exp2(float x);   /* the engine's libm-free 2^x */

#ifdef __cplusplus
}
#endif
#endif
