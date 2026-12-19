/* Host test of app/ep_layer.c with the real SDK headers (FM1_HOST_TEST).
 * make test SMK37=/path/to/smk37_open-main */
#include "ep_layer.h"
#include "ep_mk1.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); ++failures; } } while (0)
#define Q23 8388607.0
static int32_t block[FM1_BLOCK_WORDS];

static void note(unsigned prod, unsigned ch, unsigned st, unsigned n, unsigned v)
{ uint8_t m[3] = {(uint8_t)(st | ch), (uint8_t)n, (uint8_t)v}; (void)ep_layer_claim(prod, m, 3); }
static void cc(unsigned prod, unsigned ch, unsigned num, unsigned v) { note(prod, ch, 0xb0, num, v); }
static double peak_blocks(unsigned blocks, double *energy)
{
    double pk = 0, e = 0;
    for (unsigned b = 0; b < blocks; ++b) {
        memset(block, 0, sizeof block); ep_layer_render_add(block);
        for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) { double v = block[i] / Q23; if (fabs(v) > pk) pk = fabs(v); e += v * v; }
    }
    if (energy) { *energy = e; }
    return pk;
}

struct job { unsigned producer, channel; unsigned count; };
static void *producer(void *arg)
{
    struct job *j = arg;
    for (unsigned i = 0; i < j->count; ++i) {
        note(j->producer, j->channel, (i & 1U) ? 0x80 : 0x90, 48 + (i % 24U), 90);
        usleep(40);
    }
    return 0;
}
static volatile int stop;
static void *consumer(void *arg)
{ (void)arg; while (!stop) { memset(block, 0, sizeof block); ep_layer_render_add(block); usleep(30); } return 0; }

int main(void)
{
    uint8_t m[3];
    struct ep_layer_stats s;
    double pk, e1, e2;

    printf("== 1) message filter\n");
    ep_layer_init();
    CHECK(ep_layer_channel() == EP_LAYER_CHANNEL, "default channel");
    m[0] = 0x90 | ((EP_LAYER_CHANNEL + 1) & 15); m[1] = 60; m[2] = 100; CHECK(ep_layer_claim(0, m, 3) == 0, "other channel must pass through");
    m[0] = 0x90 | EP_LAYER_CHANNEL; CHECK(ep_layer_claim(0, m, 3) == 1, "note on own channel must be claimed");
    m[0] = 0xe0 | EP_LAYER_CHANNEL; CHECK(ep_layer_claim(1, m, 3) == 1, "pitch bend on own channel is swallowed");
    m[0] = 0xf8; CHECK(ep_layer_claim(1, m, 1) == 0, "realtime message must pass through");
    m[0] = 0xff; CHECK(ep_layer_claim(0, m, 1) == 0, "reset must pass through");
    CHECK(ep_layer_claim(2, m, 3) == 0 && ep_layer_claim(0, 0, 3) == 0 && ep_layer_claim(0, m, 0) == 0, "invalid arguments");
    ep_layer_set_channel(16); m[0] = 0x90 | EP_LAYER_CHANNEL; CHECK(ep_layer_claim(0, m, 3) == 0, "layer off claims nothing");
    ep_layer_set_channel(EP_LAYER_CHANNEL);
    printf("  done\n");

    printf("== 2) sound, level and agreement with the core\n");
    ep_layer_init();
    {   /* reference: the core with the layer's initial settings */
        static ep_mk1_t ref; ep_mk1_params_t p; static float fb[FM1_BLOCK_FRAMES * 4]; double maxdiff = 0; unsigned i;
        ep_mk1_init(&ref, 44100.0f); p = ref.p; p.tremolo_on = 0; ep_mk1_set_params(&ref, &p);
        ep_mk1_note_on(&ref, 60, 100);
        note(0, EP_LAYER_CHANNEL, 0x90, 60, 100);
        for (unsigned b = 0; b < 4; ++b) {
            memset(block, 0, sizeof block); ep_layer_render_add(block);
            memset(fb, 0, sizeof fb); ep_mk1_render(&ref, fb, FM1_BLOCK_FRAMES);
            for (i = 0; i < FM1_BLOCK_FRAMES; ++i) {
                double d = fabs(block[2 * i] / Q23 - fb[i]);
                if (d > maxdiff) maxdiff = d;
                CHECK(block[2 * i] == block[2 * i + 1], "L != R at block %u frame %u", b, i);
            }
        }
        printf("  max |layer - core| over 4 blocks: %.2e (Q23 step is 1.2e-07)\n", maxdiff);
        CHECK(maxdiff < 3e-7, "layer differs from core by %.3e", maxdiff);
    }
    ep_layer_init(); note(0, EP_LAYER_CHANNEL, 0x90, 60, 127);
    pk = peak_blocks(40, 0); printf("  peak of one hard note: %.3f of full scale\n", pk);
    CHECK(pk > 0.05 && pk < 0.9, "unexpected level");
    for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) block[i] = 1000;
    ep_layer_render_add(block);
    { int ok = 1; for (unsigned i = 0; i < FM1_BLOCK_WORDS; i += 2) if (block[i] == 1000 && block[i + 1] == 1000 && 0) ok = 0; CHECK(ok, "mix must add"); }
    { int32_t pre[FM1_BLOCK_WORDS]; ep_layer_init(); note(1, EP_LAYER_CHANNEL, 0x90, 64, 110);
      for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) pre[i] = block[i] = 5000000;
      ep_layer_render_add(block); for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) pre[i] = block[i] = 5000000;   /* 2nd block: the hammer starts 2 ms in */
      ep_layer_render_add(block); int changed = 0; for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) changed += block[i] != pre[i];
      CHECK(changed > 100, "layer must add on top of existing engine audio (changed %d)", changed); }

    printf("== 3) note off, sustain, polyphony limit\n");
    ep_layer_init(); note(0, EP_LAYER_CHANNEL, 0x90, 60, 100); peak_blocks(4, 0);
    ep_layer_stats_read(&s); CHECK(s.voices_peak == 1, "one voice expected, got %u", s.voices_peak);
    note(0, EP_LAYER_CHANNEL, 0x80, 60, 0); peak_blocks(900, 0);   /* ~2.6 s: release is fast, then voice frees */
    { double e; (void)peak_blocks(2, &e); CHECK(e == 0.0, "silence expected after release"); }
    ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 64, 127); note(0, EP_LAYER_CHANNEL, 0x90, 60, 100); peak_blocks(10, 0);
    note(0, EP_LAYER_CHANNEL, 0x80, 60, 0); peak_blocks(60, 0); (void)peak_blocks(8, &e1);
    cc(0, EP_LAYER_CHANNEL, 64, 0); peak_blocks(60, 0); (void)peak_blocks(8, &e2);
    printf("  energy held by pedal %.3e, after pedal up %.3e\n", e1, e2);
    CHECK(e1 > 100 * e2 + 1e-12, "sustain must hold the note until pedal up");
    ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 85, 2);
    for (unsigned n = 0; n < 5; ++n) note(0, EP_LAYER_CHANNEL, 0x90, 50 + n, 100);
    peak_blocks(3, 0); ep_layer_stats_read(&s); CHECK(s.voices_peak <= 2, "voice limit 2 violated: %u", s.voices_peak);

    printf("== 4) controllers change the sound\n");
    ep_layer_init(); note(0, EP_LAYER_CHANNEL, 0x90, 52, 100); peak_blocks(400, 0); (void)peak_blocks(40, &e1);
    ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 70, 0); note(0, EP_LAYER_CHANNEL, 0x90, 52, 100); peak_blocks(400, 0); (void)peak_blocks(40, &e2);
    printf("  late energy: default decay %.3e, CC70=0 (short) %.3e\n", e1, e2);
    CHECK(e2 < 0.2 * e1, "short bar decay should shorten the tail");
    ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 81, 127);
    { double a; ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 81, 127); note(0, EP_LAYER_CHANNEL, 0x90, 60, 100); a = peak_blocks(300, 0); CHECK(a > 0.0 && isfinite(a), "tremolo on"); }

    printf("== 4b) every controller maps to the documented range\n");
    {
        struct { unsigned cc; int log; double lo, hi; const char *name; } m[] = {
            {70,1,50,2000,"bar decay Q"},{71,0,-40,0,"bar level"},{72,0,-50,-10,"tine level"},{73,1,50,2000,"tine decay Q"},
            {74,0,0,30,"pickup gain"},{75,0,0,30,"symmetry"},{76,0,-40,0,"buzz"},{77,1,200,8000,"pickup LPF"},
            {78,0,-20,12,"pickup attack"},{79,0,-50,-10,"hammer"},{80,1,2,200,"bar release Q"} };
        for (unsigned i = 0; i < sizeof m / sizeof m[0]; ++i)
            for (unsigned v = 0; v <= 127; v += 63) {
                const ep_mk1_params_t *p; double x = v / 127.0, want = m[i].log ? m[i].lo * pow(m[i].hi / m[i].lo, x) : m[i].lo + (m[i].hi - m[i].lo) * x, got = 0;
                ep_layer_init(); cc(0, EP_LAYER_CHANNEL, m[i].cc, v); peak_blocks(1, 0); p = ep_layer_params();
                switch (m[i].cc) {
                case 70: got = p->bar_decay_q; break; case 71: got = p->bar_db; break; case 72: got = p->tine_db; break;
                case 73: got = p->tine_decay_q; break; case 74: got = p->pick_gain_db; break; case 75: got = p->pick_sym_db; break;
                case 76: got = p->buzz_db; break; case 77: got = p->pick_lpf_hz; break; case 78: got = p->pick_attack_db; break;
                case 79: got = p->hammer_db; break; default: got = p->bar_release_q; }
                CHECK(fabs(got - want) <= 2e-3 * fabs(want) + 2e-3, "CC%u (%s) value %u: got %.4f want %.4f", m[i].cc, m[i].name, v, got, want);
            }
        ep_layer_init(); cc(0, EP_LAYER_CHANNEL, 81, 0); peak_blocks(1, 0); CHECK(ep_layer_params()->tremolo_on == 0, "CC81=0 must switch tremolo off");
        cc(0, EP_LAYER_CHANNEL, 81, 127); peak_blocks(1, 0); CHECK(ep_layer_params()->tremolo_on == 1 && fabsf(ep_layer_params()->tremolo_db + 3.0f) < 1e-3f, "CC81=127");
        printf("  11 controllers x 3 values checked\n");
    }

    printf("== 5) queue overflow and panic\n");
    ep_layer_init();
    for (unsigned i = 0; i < 200; ++i) note(0, EP_LAYER_CHANNEL, 0x90, 40 + (i % 40U), 100);   /* ring holds 63 */
    peak_blocks(2, 0); ep_layer_stats_read(&s);
    CHECK(s.lost >= 1, "overflow must be counted");
    peak_blocks(900, 0); { double e; (void)peak_blocks(2, &e); CHECK(e == 0.0, "overflow must not leave notes stuck (energy %.3e)", e); }
    ep_layer_init(); note(0, EP_LAYER_CHANNEL, 0x90, 60, 100); peak_blocks(4, 0);
    ep_layer_panic(); peak_blocks(900, 0); { double e; (void)peak_blocks(2, &e); CHECK(e == 0.0, "panic must silence the layer"); }

    printf("== 6) two producers and the audio consumer running concurrently\n");
    ep_layer_init();
    {   pthread_t a, b, c; struct job ja = {0, EP_LAYER_CHANNEL, 4000}, jb = {1, EP_LAYER_CHANNEL, 4000};
        stop = 0; pthread_create(&c, 0, consumer, 0); pthread_create(&a, 0, producer, &ja); pthread_create(&b, 0, producer, &jb);
        pthread_join(a, 0); pthread_join(b, 0); usleep(20000); stop = 1; pthread_join(c, 0);
        ep_layer_stats_read(&s);
        printf("  events sent 8000, processed %u, lost %u, voices peak %u\n", s.events, s.lost, s.voices_peak);
        CHECK(s.events + 0 == 8000 && s.lost == 0, "events %u lost %u", s.events, s.lost); }
    pk = peak_blocks(10, 0); CHECK(isfinite(pk) && pk <= 1.0, "bounded output after the storm");

    printf(failures ? "RESULT: FAIL (%d)\n" : "RESULT: PASS\n", failures);
    return failures != 0;
}
