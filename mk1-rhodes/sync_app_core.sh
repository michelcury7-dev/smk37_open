#!/bin/sh
# Generates ../app/ep_mk1.h and ../app/ep_mk1.inc from the portable core in src/:
#  - 6 voices by default (raise after measuring on hardware)
#  - audio-path code placed in RAM on the device build (SDK requirement, see fm1.h)
# ep_mk1.inc is INCLUDED by app/midi_router.c so Build.ps1 compiles it with that unit's -Oz flags.
set -e
cd "$(dirname "$0")"
sed -e 's|^#define EP_MK1_VOICES 8$|#define EP_MK1_VOICES 6          /* unmeasured on hardware: raise to 8 if the audio budget allows */|' \
    -e 's|^#ifndef EP_MK1_VOICES$|#ifndef FM1_HOST_TEST\n#define EP_MK1_RAM_CODE          /* audio-path code must live in RAM (see SDK fm1.h) */\n#endif\n#ifndef EP_MK1_VOICES|' \
    src/ep_mk1.h > ../app/ep_mk1.h
{ printf '%s\n' '/* SPDX-License-Identifier: BSD-3-Clause */' '/* Generated from mk1-rhodes/src/ep_mk1.c by sync_app_core.sh; included by app/midi_router.c. */'; cat src/ep_mk1.c; } > ../app/ep_mk1.inc
