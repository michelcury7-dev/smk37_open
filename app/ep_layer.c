/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Intentionally empty: the layer code is in app/ep_layer.inc, which app/midi_router.c includes so that
 * Build.ps1 compiles it with that unit's size-optimised flags. Keeping this file avoids a duplicate
 * definition if an older copy of it is still present in your tree. */
typedef int ep_layer_stub_layer;
