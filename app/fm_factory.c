/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "fm_patch.h"

#ifdef FM1_KEEP_FACTORY_DX7
/* ---- original module: built-in 128-voice DX7 bank (about 10 KB of Flash) ---- */

/* Immutable Flash data, shared by firmware and WASM. Never seed user Flash:
 * saved banks take precedence, and existing projects carry their own patches. */
#include "factory_dx7_packed.inc"
FM1_DSP_CODE void groove_fm_factory(uint8_t patch[156], unsigned program)
{
    uint8_t raw[128], stack[FACTORY_STACK];
    unsigned voice=program%128U, out=0;
    for(unsigned i=factory_offsets[voice];i<factory_offsets[voice+1];++i) {
        unsigned depth=0;stack[depth++]=factory_tokens[i];
        do {
            unsigned token=stack[--depth];
            if(token<128) {
                unsigned field=out<102 ? (out%6U)*17U+out/6U : out;
                raw[field]=(uint8_t)token;++out;
            }
            else {
                unsigned pair=(token-128)*2;
                stack[depth++]=factory_pairs[pair+1];
                stack[depth++]=factory_pairs[pair];
            }
        } while(depth);
    }
    groove_fm_unpack(patch,raw);
}
#else
/* mk1-rhodes edition: the SMK-37 image is within a few KB of the packager's limit, so the 128-voice
 * DX7 factory bank is replaced by the standard DX7 "INIT VOICE". The DX7 engine still works with
 * saved user banks and SysEx. Build with -DFM1_KEEP_FACTORY_DX7 to restore the bank (and free
 * the space elsewhere). The voice is built in code: no Flash reads in the audio context. */
FM1_DSP_CODE void groove_fm_factory(uint8_t patch[156], unsigned program)
{
    uint8_t raw[128];
    unsigned i;
    static const char name[] = "INIT VOICE";
    (void)program;
    for (i = 0; i < 128; ++i) raw[i] = 0;
    for (i = 0; i < 6; ++i) {
        uint8_t *op = raw + i * 17U;
        op[0] = op[1] = op[2] = op[3] = 99;      /* EG rates 1-4 */
        op[4] = op[5] = op[6] = 99;              /* EG levels 1-3 (level 4 stays 0) */
        op[8] = 39;                              /* keyboard level-scaling break point */
        op[12] = 7U << 3;                        /* detune centre */
        op[14] = (i == 5U) ? 99 : 0;             /* only operator 1 (last in packed order) is audible */
        op[15] = 2;                              /* coarse ratio 1, ratio mode */
    }
    for (i = 0; i < 4; ++i) { raw[102 + i] = 99; raw[106 + i] = 50; }   /* pitch EG */
    raw[111] = 8; raw[112] = 35; raw[116] = 49; raw[117] = 24;          /* oscillator key sync, LFO, transpose */
    for (i = 0; i < 10; ++i) raw[118 + i] = (uint8_t)name[i];
    groove_fm_unpack(patch, raw);
}
#endif
