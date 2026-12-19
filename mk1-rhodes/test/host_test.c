/* Host test for the DSP core.
 * 1) numeric comparison with reference renders of the original patch graph
 *    (python epref.py -> ref_*.f32), 2) stability/bounds, 3) demo WAV files.
 * Build: see Makefile. */
#include "ep_mk1.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

#define FS 44100.0f
#define N  (44100 * 5)
static float buf[N], ref[N];

static void write_wav(const char *path, const float *x, unsigned n)
{
    FILE *f = fopen(path, "wb");
    uint32_t data = n * 2, riff = 36 + data, sr = (uint32_t)FS, br = sr * 2, sixteen = 16;
    uint16_t fmt = 1, ch = 1, ba = 2, bits = 16; unsigned i;
    if (!f) return;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&sixteen, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (i = 0; i < n; i++) {
        float v = x[i] * 32767.0f; int16_t s = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

/* render raw voice: note on at 0, note off at 3 s, 64-sample blocks */
static void render_note(ep_mk1_t *e, unsigned note, unsigned vel, float *out, int raw)
{
    unsigned pos = 0, off = 3 * 44100, released = 0;
    memset(out, 0, sizeof(float) * N);
    ep_mk1_note_on(e, note, vel);
    while (pos < N) {
        unsigned blk = N - pos < 64 ? N - pos : 64;
        if (!released && pos >= off) { ep_mk1_note_off(e, note); released = 1; }
        if (!released && pos + blk > off) blk = off - pos;       /* land exactly on the off sample */
        if (raw) ep_mk1_render_raw(e, out + pos, blk); else ep_mk1_render(e, out + pos, blk);
        pos += blk;
    }
}

int main(void)
{
    static ep_mk1_t e;
    const int cases[][2] = {{36,30},{36,127},{48,80},{60,40},{60,127},{72,80},{72,127},{84,127},{96,100}};
    unsigned c, i, fail = 0, have_ref = 0;
    char name[64];

    printf("== 1) render against reference of the original patch graph (float32 drifts in phase on low notes; see compare.py)\n");
    for (c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        FILE *f; double se = 0, sr = 0, mx = 0, pk = 0;
        snprintf(name, sizeof name, "ref_%d_%d.f32", cases[c][0], cases[c][1]);
        f = fopen(name, "rb");
        if (!f) { printf("  %-16s (no reference file, run gen_ref.py)\n", name); continue; }
        if (fread(ref, 4, N, f) != N) { fclose(f); continue; }
        fclose(f); have_ref = 1;
        ep_mk1_init(&e, FS);
        { ep_mk1_params_t pp = e.p; pp.plugin_ratio = 1.0f; ep_mk1_set_params(&e, &pp); }  /* reference graph is the as-designed model */
        render_note(&e, cases[c][0], cases[c][1], buf, 1);
        { char cn[64]; FILE *cf; snprintf(cn, sizeof cn, "c_%d_%d.f32", cases[c][0], cases[c][1]);
          cf = fopen(cn, "wb"); if (cf) { fwrite(buf, 4, N, cf); fclose(cf); } }
        for (i = 0; i < N; i++) {
            double d = (double)buf[i] - ref[i];
            se += d * d; sr += (double)ref[i] * ref[i];
            if (fabs(d) > mx) mx = fabs(d);
            if (fabs(ref[i]) > pk) pk = fabs(ref[i]);
        }
        printf("  note %3d vel %3d: ref peak %.3f  max err %.2e  rel RMS err %.2e  %s\n",
               cases[c][0], cases[c][1], pk, mx, sqrt(se / (sr + 1e-30)),
               "(waveform error is informational; pass/fail is compare.py)");
    }
    if (!have_ref) fail = 1;

    printf("== 2) stability\n");
    {
        const unsigned chord[] = { 48, 55, 60, 64, 67, 71, 74, 79 }; unsigned pos = 0, rel = 0;
        double pk = 0; int bad = 0;
        ep_mk1_init(&e, FS); memset(buf, 0, sizeof buf);
        for (i = 0; i < 8; i++) ep_mk1_note_on(&e, chord[i], 100 + i * 3);
        while (pos < N) {
            unsigned blk = N - pos < 64 ? N - pos : 64;
            if (!rel && pos >= 44100 * 2) { for (i = 0; i < 8; i++) ep_mk1_note_off(&e, chord[i]); rel = 1; }
            ep_mk1_render(&e, buf + pos, blk); pos += blk;
        }
        for (i = 0; i < N; i++) { if (!isfinite(buf[i])) bad++; else if (fabs(buf[i]) > pk) pk = fabs(buf[i]); }
        printf("  8-voice chord with tremolo+master tanh: peak %.3f nonfinite %d active at end %u\n",
               pk, bad, ep_mk1_active_voices(&e));
        if (bad || pk > 1.0 || ep_mk1_active_voices(&e)) fail = 1;
        write_wav("chord_tremolo_on.wav", buf, N);
        { ep_mk1_params_t p = e.p; p.tremolo_on = 0; ep_mk1_init(&e, FS); ep_mk1_set_params(&e, &p); }
        memset(buf, 0, sizeof buf); pos = 0; rel = 0;
        for (i = 0; i < 8; i++) ep_mk1_note_on(&e, chord[i], 100 + i * 3);
        while (pos < N) {
            unsigned blk = N - pos < 64 ? N - pos : 64;
            if (!rel && pos >= 44100 * 2) { for (i = 0; i < 8; i++) ep_mk1_note_off(&e, chord[i]); rel = 1; }
            ep_mk1_render(&e, buf + pos, blk); pos += blk;
        }
        write_wav("chord_tremolo_off.wav", buf, N);
    }
    {   /* voice stealing: 24 notes into 8 voices */
        int bad = 0;
        ep_mk1_init(&e, FS); memset(buf, 0, sizeof buf);
        for (i = 0; i < 24; i++) { ep_mk1_note_on(&e, 36 + i * 2, 110); ep_mk1_render(&e, buf + i * 1000, 1000); }
        for (i = 0; i < 24000; i++) if (!isfinite(buf[i]) || fabs(buf[i]) > 1.0f) bad++;
        printf("  voice stealing x24: bad samples %d\n", bad); if (bad) fail = 1;
    }
    {   /* sustain pedal: released key keeps ringing until pedal up */
        float a, b; unsigned k;
        ep_mk1_init(&e, FS); memset(buf, 0, sizeof buf);
        ep_mk1_sustain(&e, 1); ep_mk1_note_on(&e, 60, 100);
        ep_mk1_render_raw(&e, buf, 22050); ep_mk1_note_off(&e, 60);
        ep_mk1_render_raw(&e, buf + 22050, 22050);
        a = 0; for (k = 0; k < 4410; k++) a += fabsf(buf[22050 + 17640 + k]);
        ep_mk1_sustain(&e, 0); ep_mk1_render_raw(&e, buf + 44100, 22050);
        b = 0; for (k = 0; k < 4410; k++) b += fabsf(buf[44100 + 17640 + k]);
        printf("  sustain: level while held %.3f, after pedal up %.5f %s\n", a, b, (a > 20 * b) ? "OK" : "FAIL");
        if (!(a > 20 * b)) fail = 1;
    }

    printf("== 3) demo files\n");
    {
        ep_mk1_params_t p; const unsigned notes[] = { 48, 60, 72 };
        for (c = 0; c < 3; c++) for (i = 0; i < 2; i++) {
            ep_mk1_init(&e, FS); p = e.p; p.tremolo_on = 0; ep_mk1_set_params(&e, &p);
            render_note(&e, notes[c], i ? 120 : 40, buf, 0);
            snprintf(name, sizeof name, "note%u_vel%u.wav", notes[c], i ? 120u : 40u);
            write_wav(name, buf, N);
        }
        printf("  wrote note*_vel*.wav, chord_tremolo_{on,off}.wav\n");
    }
    {   clock_t t0; double s; unsigned k;
        ep_mk1_init(&e, FS);
        for (i = 0; i < 8; i++) ep_mk1_note_on(&e, 48 + i * 3, 100);
        t0 = clock();
        for (k = 0; k < 100; k++) { memset(buf, 0, 4096 * 4); ep_mk1_render(&e, buf, 4096); }
        s = (double)(clock() - t0) / CLOCKS_PER_SEC;
        printf("  host speed: %.0f ns per voice-sample (informational, not the target CPU)\n",
               s * 1e9 / (100.0 * 4096.0 * 8.0));
    }
    printf(fail ? "RESULT: FAIL\n" : "RESULT: PASS\n");
    return fail;
}
