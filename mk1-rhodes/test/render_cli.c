/* render_cli note vel seconds fs base_hz ratio out.f32 : one note, tremolo off, via ep_mk1_render */
#include "ep_mk1.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v)
{
    static ep_mk1_t e; ep_mk1_params_t p; unsigned note, vel, n, pos = 0; float fs; float *buf; FILE *f;
    if (c < 8) return 1;
    note = atoi(v[1]); vel = atoi(v[2]); n = (unsigned)(atof(v[3]) * atof(v[4])); fs = (float)atof(v[4]);
    ep_mk1_init(&e, fs); p = e.p; p.base_hz = (float)atof(v[5]); p.plugin_ratio = (float)atof(v[6]); p.tremolo_on = 0;
    ep_mk1_set_params(&e, &p);
    buf = calloc(n, 4); ep_mk1_note_on(&e, note, vel);
    while (pos < n) { unsigned b = n - pos < 64 ? n - pos : 64; ep_mk1_render(&e, buf + pos, b); pos += b; }
    f = fopen(v[7], "wb"); fwrite(buf, 4, n, f); fclose(f); return 0;
}
