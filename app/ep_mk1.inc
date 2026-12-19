/* SPDX-License-Identifier: BSD-3-Clause */
/* Generated from mk1-rhodes/src/ep_mk1.c by sync_app_core.sh; included by app/midi_router.c. */
/* SPDX-License-Identifier: BSD-3-Clause
 * mk1-rhodes DSP core v2. See ep_mk1.h and CREDITS.md. */
#include "ep_mk1.h"
#ifdef EP_MK1_LIBM
#include <math.h>
#endif
#include <string.h>

/* Keeps LTO from copying these into every caller: on the chip that costs kilobytes. */
#define EP_NOINLINE __attribute__((noinline))
#define EP_PI   3.14159265358979f
#define EP_TWO_PI 6.28318530717958647692f
#define EP_LN2  0.69314718056f
#define EP_FILT_Q 0.404061f           /* Q used by every HPF/LPF in the patch */
#define EP_PULSE_DELAY_S 0.002f       /* patch starts the hammer 2 ms after note-on */
#define EP_SILENCE_LIMIT 8000u
#define EP_SILENCE_EPS   1.0e-6f


/* ---- math: no libm in the audio path (the firmware engines do the same) ----
 * Define EP_MK1_LIBM to use the C library instead (host reference builds). */
#ifdef EP_MK1_LIBM
static float ep_exp2(float x) { return powf(2.0f, x); }
static float ep_sin(float x)  { return sinf(x); }
static float ep_cos(float x)  { return cosf(x); }
#else
static EP_NOINLINE EP_MK1_CODE float ep_exp2(float x)
{
    int n; float a, p; union { uint32_t u; float f; } s;
    if (x > 120.0f) x = 120.0f; else if (x < -120.0f) x = -120.0f;
    n = (int)(x + (x < 0.0f ? -0.5f : 0.5f));
    a = (x - (float)n) * 0.6931471805599453f;
    p = 1.0f + a * (1.0f + a * (0.5f + a * (1.0f/6.0f + a * (1.0f/24.0f + a * (1.0f/120.0f + a / 720.0f)))));
    s.u = (uint32_t)(n + 127) << 23;
    return p * s.f;
}
static EP_NOINLINE EP_MK1_CODE float ep_sin(float x)          /* radians, any range */
{
    float k = x * (1.0f / EP_TWO_PI), q;
    k -= (float)(int)(k + (k < 0.0f ? -0.5f : 0.5f));        /* -0.5 .. 0.5 turns */
    x = k * EP_TWO_PI;
    if (x >  EP_PI * 0.5f) x =  EP_PI - x;
    if (x < -EP_PI * 0.5f) x = -EP_PI - x;
    q = x * x;
    return x * (1.0f + q * (-1.0f/6.0f + q * (1.0f/120.0f + q * (-1.0f/5040.0f
              + q * (1.0f/362880.0f - q / 39916800.0f)))));
}
static EP_NOINLINE EP_MK1_CODE float ep_cos(float x)          /* direct series: accurate for small angles */
{
    float k = x * (1.0f / EP_TWO_PI), q, sign = 1.0f;
    k -= (float)(int)(k + (k < 0.0f ? -0.5f : 0.5f));
    x = k * EP_TWO_PI; if (x < 0.0f) x = -x;                       /* 0 .. pi */
    if (x > EP_PI * 0.5f) { x = EP_PI - x; sign = -1.0f; }
    q = x * x;
    return sign * (1.0f + q * (-0.5f + q * (1.0f/24.0f + q * (-1.0f/720.0f
                  + q * (1.0f/40320.0f - q / 3628800.0f)))));
}
#endif

static EP_NOINLINE EP_MK1_CODE float ep_dbf(float db) { return ep_exp2(db * 0.16609640474f); }  /* 10^(db/20) */
static EP_MK1_CODE void ep_zero(void *p, unsigned bytes)   /* no libc: usable from the audio ISR */
{
    volatile uint32_t *w = (volatile uint32_t *)p; unsigned i;
    for (i = 0; i < bytes / 4U; i++) w[i] = 0;
}
static EP_MK1_CODE float ep_clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

/* hv.tanh from the patch: clip(+-3), x(27+x^2)/(27+9x^2) */
static inline __attribute__((always_inline)) EP_MK1_CODE float ep_tanh(float x)
{
    if (x > 3.0f) x = 3.0f; else if (x < -3.0f) x = -3.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* ---- RBJ biquads, TDF2 ------------------------------------------------ */
typedef enum { EP_BQ_BPF_CS, EP_BQ_HPF, EP_BQ_LPF } ep_bq_kind;

static EP_NOINLINE EP_MK1_CODE void ep_bq_set(ep_bq_t *f, ep_bq_kind k, float fc, float q, float fs, float fmax)
{
    float w, c, s, al, a0;
    fc = ep_clampf(fc, 20.0f, fmax);
    w = EP_TWO_PI * fc / fs; c = ep_cos(w); s = ep_sin(w); al = s / (2.0f * q); a0 = 1.0f + al;
    f->a1 = -2.0f * c / a0;
    f->a2 = (1.0f - al) / a0;
    switch (k) {
    case EP_BQ_BPF_CS: f->b0 = s * 0.5f / a0; f->b1 = 0.0f; f->b2 = -f->b0; break;
    case EP_BQ_HPF:    f->b0 = (1.0f + c) * 0.5f / a0; f->b1 = -(1.0f + c) / a0; f->b2 = f->b0; break;
    default:        f->b0 = (1.0f - c) * 0.5f / a0; f->b1 = (1.0f - c) / a0;  f->b2 = f->b0; break;
    }
}
static inline __attribute__((always_inline)) EP_MK1_CODE float ep_bq_run(ep_bq_t *f, float x)
{
    float y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

/* ---- half-sine pulse by recurrence: sin(pi*n/T), n = 0..T ---------------- */
static EP_NOINLINE EP_MK1_CODE void ep_pulse_start(ep_pulse_t *p, float T, float amp, uint32_t delay)
{
    float th = EP_PI / T;
    p->k = 2.0f * ep_cos(th);
    p->s2 = 0.0f;               /* sin(0)        */
    p->s1 = ep_sin(th);           /* sin(theta)    */
    p->amp = amp;
    p->delay = delay;
    p->left = (uint32_t)(T + 0.5f);
}
static inline __attribute__((always_inline)) EP_MK1_CODE float ep_pulse_next(ep_pulse_t *p)
{
    float y;
    if (p->delay) { p->delay--; return 0.0f; }
    if (!p->left) return 0.0f;
    y = p->s2;                  /* value for the current sample */
    { float n = p->k * p->s1 - p->s2; p->s2 = p->s1; p->s1 = n; }
    p->left--;
    return y * p->amp;
}

/* ---- public API ------------------------------------------------------- */
void ep_mk1_defaults(ep_mk1_params_t *p)
{
    p->hammer_db = -30; p->bar_db = -6; p->tine_db = -30; p->tine_send_db = -21;
    p->noteoff_db = -36; p->pick_gain_db = 15; p->pick_attack_db = 3;
    p->pick_level_db = -6; p->pick_sym_db = 15; p->buzz_db = -9; p->buzz_phase = 1.0f;
    p->bar_decay_q = 1000; p->bar_release_q = 10; p->tine_decay_q = 500;
    p->tine_hpf_hz = 2000; p->pick_lpf_hz = 1000; p->tine_ratio1 = 7; p->tine_ratio2 = 20;
    p->master_db = 0; p->base_hz = 440; p->plugin_ratio = 1.0884f; p->tremolo_on = 1; p->tremolo_hz = 3; p->tremolo_db = -9;
}

EP_MK1_CODE void ep_mk1_set_params(ep_mk1_t *e, const ep_mk1_params_t *p)
{
    e->p = *p;
    e->p.bar_decay_q   = ep_clampf(e->p.bar_decay_q,   1.0f, 2000.0f);
    e->p.bar_release_q = ep_clampf(e->p.bar_release_q, 1.0f, 2000.0f);
    e->p.tine_decay_q  = ep_clampf(e->p.tine_decay_q,  1.0f, 2000.0f);
    e->p.tine_hpf_hz   = ep_clampf(e->p.tine_hpf_hz,  20.0f, 20000.0f);
    e->p.pick_lpf_hz   = ep_clampf(e->p.pick_lpf_hz,  20.0f, 20000.0f);
    e->p.tine_ratio1   = ep_clampf(e->p.tine_ratio1,   0.0f, 30.0f);
    e->p.tine_ratio2   = ep_clampf(e->p.tine_ratio2,   0.0f, 30.0f);
    e->p.pick_sym_db   = ep_clampf(e->p.pick_sym_db,   0.0f, 30.0f);
    e->p.buzz_phase    = ep_clampf(e->p.buzz_phase,   -1.0f, 1.0f);
    e->p.base_hz       = ep_clampf(e->p.base_hz,      100.0f, 1000.0f);
    e->p.plugin_ratio  = ep_clampf(e->p.plugin_ratio,   0.5f, 2.0f);
    e->g_ham = ep_dbf(e->p.hammer_db);      e->g_bar  = ep_dbf(e->p.bar_db);
    e->g_tin = ep_dbf(e->p.tine_db);        e->g_snd  = ep_dbf(e->p.tine_send_db);
    e->g_off = ep_dbf(e->p.noteoff_db);     e->g_pgan = ep_dbf(e->p.pick_gain_db);
    e->g_patk= ep_dbf(e->p.pick_attack_db); e->g_plvl = ep_dbf(e->p.pick_level_db);
    e->g_sym = ep_dbf(e->p.pick_sym_db);    e->g_sym_inv = ep_exp2(-e->g_sym);
    e->g_buz = ep_dbf(e->p.buzz_db) * e->p.buzz_phase;
    e->g_master = ep_dbf(e->p.master_db);
    e->g_tre_depth = ep_dbf(e->p.tremolo_db);
}

void ep_mk1_init(ep_mk1_t *e, float fs)
{
    ep_mk1_params_t p;
    memset(e, 0, sizeof *e);
    e->fs = fs; e->max_voices = EP_MK1_VOICES;
    ep_mk1_defaults(&p);
    ep_mk1_set_params(e, &p);
}

static EP_MK1_CODE ep_mk1_voice_t *ep_alloc_voice(ep_mk1_t *e, unsigned note)
{
    unsigned i; ep_mk1_voice_t *best = &e->v[0];
    unsigned n = e->max_voices ? e->max_voices : EP_MK1_VOICES;
    for (i = 0; i < EP_MK1_VOICES; i++) if (e->v[i].active && e->v[i].note == note) return &e->v[i];
    for (i = 0; i < n; i++) if (!e->v[i].active) return &e->v[i];
    for (i = 0; i < n; i++) if (e->v[i].released && e->v[i].age < best->age) best = &e->v[i];
    if (best->released) return best;
    best = &e->v[0];
    for (i = 1; i < n; i++) if (e->v[i].age < best->age) best = &e->v[i];
    return best;
}

EP_MK1_CODE void ep_mk1_note_on(ep_mk1_t *e, unsigned note, unsigned velocity)
{
    ep_mk1_voice_t *v; const ep_mk1_params_t *p = &e->p; float fs = e->fs, f0, norm;
    if (velocity == 0) { ep_mk1_note_off(e, note); return; }
    if (velocity > 127) velocity = 127;
    if (note > 127) note = 127;
    v = ep_alloc_voice(e, note);
    ep_zero(v, (unsigned)sizeof *v);
    f0 = p->base_hz * ep_exp2(((float)note - 69.0f) * (1.0f / 12.0f));
    f0 = ep_clampf(f0, 20.0f, 20000.0f);
    v->f0 = f0; v->T = fs / f0 * p->plugin_ratio; v->note = (uint8_t)note;
    norm = ((float)velocity - 1.0f) / 126.0f;
    v->vamp = ep_exp2(-5.0f * (1.0f - norm));       /* velocity -> amplitude, patch: 2^(-5(1-v)) */
    ep_pulse_start(&v->ham, v->T, v->vamp, (uint32_t)(EP_PULSE_DELAY_S * fs));
    ep_bq_set(&v->bar,  EP_BQ_BPF_CS, f0, p->bar_decay_q, fs, 20000.0f);
    ep_bq_set(&v->tin1, EP_BQ_BPF_CS, f0 * p->tine_ratio1, p->tine_decay_q, fs, 20000.0f);
    ep_bq_set(&v->tin2, EP_BQ_BPF_CS, f0 * p->tine_ratio2, p->tine_decay_q, fs, 20000.0f);
    ep_bq_set(&v->hp_tine, EP_BQ_HPF, p->tine_hpf_hz * p->plugin_ratio, EP_FILT_Q, fs, 0.5f * fs);
    ep_bq_set(&v->lp_pick, EP_BQ_LPF, p->pick_lpf_hz * p->plugin_ratio, EP_FILT_Q, fs, 0.5f * fs);
    ep_bq_set(&v->hp_pick, EP_BQ_HPF, f0, EP_FILT_Q, fs, 0.5f * fs);
    v->active = 1; v->age = ++e->clock;
}

static EP_NOINLINE EP_MK1_CODE void ep_voice_release(ep_mk1_t *e, ep_mk1_voice_t *v)
{
    /* patch: Q of the tone bar switches to Tone Bar Release (state kept) and a
     * small half-sine "note-off impulse" excites the bar. */
    float q = e->p.bar_release_q, w, s, al, a0, c;
    w = EP_TWO_PI * ep_clampf(v->f0, 20.0f, 20000.0f) / e->fs; c = ep_cos(w); s = ep_sin(w);
    al = s / (2.0f * q); a0 = 1.0f + al;
    v->bar.b0 = s * 0.5f / a0; v->bar.b2 = -v->bar.b0; v->bar.a1 = -2.0f * c / a0; v->bar.a2 = (1.0f - al) / a0;
    ep_pulse_start(&v->off, v->T, e->g_off, 0);
    v->released = 1; v->held = 0;
}

EP_MK1_CODE void ep_mk1_note_off(ep_mk1_t *e, unsigned note)
{
    unsigned i;
    for (i = 0; i < EP_MK1_VOICES; i++) {
        ep_mk1_voice_t *v = &e->v[i];
        if (!v->active || v->released || v->note != note) continue;
        if (e->sustain) v->held = 1; else ep_voice_release(e, v);
    }
}

EP_MK1_CODE void ep_mk1_release_all(ep_mk1_t *e)
{
    unsigned i;
    for (i = 0; i < EP_MK1_VOICES; i++)
        if (e->v[i].active && !e->v[i].released) ep_voice_release(e, &e->v[i]);
}

EP_MK1_CODE void ep_mk1_sustain(ep_mk1_t *e, unsigned on)
{
    unsigned i;
    e->sustain = on ? 1 : 0;
    if (!on) for (i = 0; i < EP_MK1_VOICES; i++)
        if (e->v[i].active && e->v[i].held) ep_voice_release(e, &e->v[i]);
}

EP_MK1_CODE void ep_mk1_all_off(ep_mk1_t *e)
{ unsigned i; for (i = 0; i < EP_MK1_VOICES; i++) e->v[i].active = 0; e->sustain = 0; }

EP_MK1_CODE unsigned ep_mk1_active_voices(const ep_mk1_t *e)
{ unsigned i, n = 0; for (i = 0; i < EP_MK1_VOICES; i++) n += e->v[i].active; return n; }

EP_NOINLINE EP_MK1_CODE void ep_mk1_render_raw(ep_mk1_t *e, float *out, unsigned frames)
{
    unsigned i, n;
    for (i = 0; i < EP_MK1_VOICES; i++) {
        ep_mk1_voice_t *v = &e->v[i];
        if (!v->active) continue;
        for (n = 0; n < frames; n++) {
            float H = ep_pulse_next(&v->ham);
            float xb = H + ep_pulse_next(&v->off);
            float bar = ep_bq_run(&v->bar, xb);
            float hh  = ep_bq_run(&v->hp_tine, H);
            float tin = ep_bq_run(&v->tin1, hh) + ep_bq_run(&v->tin2, hh);
            /* pickup input: LPF(H*attack + 0.708*bar)*gain + tine send */
            float pin = ep_bq_run(&v->lp_pick, H * e->g_patk + 0.707946f * bar) * e->g_pgan
                      + tin * e->g_snd;
            float t = ep_tanh(pin);
            float y = (ep_exp2(e->g_sym * t) - 1.0f) * e->g_sym_inv;   /* (2^(S t)-1)/2^S */
            float y2 = y * y;
            float pick = ep_bq_run(&v->hp_pick, y * e->g_plvl + e->g_buz * y2 * y2);
            float o = H * e->g_ham + pick + 0.707946f * bar * e->g_bar + tin * e->g_tin;
            out[n] += o;
            if (o < EP_SILENCE_EPS && o > -EP_SILENCE_EPS && v->ham.left == 0 && v->ham.delay == 0) {
                if (++v->quiet > EP_SILENCE_LIMIT) { v->active = 0; break; }
            } else v->quiet = 0;
        }
    }
}

EP_MK1_CODE void ep_mk1_render(ep_mk1_t *e, float *out, unsigned frames)
{
    float tmp[64];
    unsigned pos = 0, n;
    while (pos < frames) {
        unsigned blk = frames - pos > 64 ? 64 : frames - pos;
        ep_zero(tmp, (unsigned)sizeof tmp);
        ep_mk1_render_raw(e, tmp, blk);
        for (n = 0; n < blk; n++) {
            float g = 1.0f;
            if (e->p.tremolo_on) {      /* approximation of the patch tremolo: sine, depth in dB */
                g = 1.0f - e->g_tre_depth * (0.5f - 0.5f * ep_cos(EP_TWO_PI * e->tre_phase));
                e->tre_phase += e->p.tremolo_hz / e->fs;
                if (e->tre_phase >= 1.0f) e->tre_phase -= 1.0f;
            }
            out[pos + n] += ep_tanh(0.5f * tmp[n] * g * e->g_master);   /* patch: /~ 2 before master */
        }
        pos += blk;
    }
}

EP_MK1_CODE float ep_mk1_exp2(float x) { return ep_exp2(x); }
EP_MK1_CODE void ep_mk1_set_voice_limit(ep_mk1_t *e, unsigned n)
{ e->max_voices = (uint8_t)(n < 1 ? 1 : n > EP_MK1_VOICES ? EP_MK1_VOICES : n); }
