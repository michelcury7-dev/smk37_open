# mk1-rhodes for the M-VAVE SMK-37 (Pro and Elite)

An electric piano with the sound of **EP-MK1** (hammer, tone bar, tines and a distorting pickup,
by Mike Moreno), added to the SMK37 OPEN firmware as a playable layer.

## Get the firmware
The `.fwsc` packages are built by GitHub Actions (Windows runner with the JieLi 2.5.3 toolchain):
**Actions → Build mk1-rhodes firmware → latest run → Artifacts**

| Artifact | Contents |
|---|---|
| `SMK37_PRO_MK1_RHODES` / `SMK37_ELITE_MK1_RHODES` | the `.fwsc` and its SHA-256 |
| `workbench_pro` / `workbench_elite` | the official browser workbench with this firmware embedded |
| `reports_*` | build and memory reports (useful if a build fails) |

Local build on Windows (toolchain installed to `C:\JL\pi32`, see the SDK README):

    .\sdk\Build.ps1 -Model pro -FirmwareOnly -Toolchain 'C:\JL\pi32'      # or -Model elite
    # result: build\pro\generated\SMK37_PRO_OPEN.fwsc

## Flash
- **Official way:** open the `workbench_*` page in Chrome/Edge, back up your projects, voices and
  samples, connect the matching model (Pro or Elite are not interchangeable) and follow *Device update*.
  Keep power and USB connected until it finishes. *Restore factory V16* brings the stock firmware back.
- A standalone `.fwsc` needs a flasher that accepts it (the same one you use for other community
  `.fwsc` releases). Choose the file that matches your model.

## Play
- **Channel 1 is the piano's channel** (`EP_LAYER_CHANNEL` in `app/ep_layer.h`).
- **The keyboard:** by default KEY plays track 1, whose input channel is 1, so the keys play the piano
  straight away. If you assigned KEY to another track, set that track's **IN CH to 1**
  (SEQ 6/7 MIDI TRACK, K1).
- **External MIDI** (USB, Bluetooth, DIN): anything sent on **channel 1** plays the piano.
- The other engines remain on channels 2 to 8 and 10 (tracks 2 to 8). Track 1's own engine gets no live
  notes while the layer owns channel 1; its sequencer pattern still plays it.
- Controllers on channel 1: CC 70 bar decay, 71 bar level, 72 tine level, 73 tine decay, 74 pickup gain,
  75 symmetry, 76 buzz, 77 pickup low-pass, 78 pickup attack, 79 hammer, 80 bar release,
  81 tremolo (0 = off), 85 polyphony limit (1–6), 64 sustain, 123 all notes off.
- Settings return to the validated defaults at power-up.

## What it is not
A live-play layer. The sealed sound engine of the SDK cannot be extended by the app, so the piano
is not a sixth source in the track list, the internal sequencer/arpeggiator cannot trigger it, it has no
screen page, and it is not stored in projects. Mono, added to both channels before master gain.

## Status
Tested on a PC: the DSP core against the original patch graph and against recordings of the real
plugin (VALIDATION.md), and the firmware layer with this repository's SDK headers (`make -C mk1-rhodes
test test-layer`, run by CI). **Not yet tested on a real SMK-37**: CPU load with 6 voices, RAM placement
and Flash-write behaviour. If the keyboard glitches, lower the polyphony with CC 85 and report the
`fm1_audio_stats` values.

## Flash size (why the DX7 factory bank is gone)
The packager accepts an application image of at most **453,921 bytes**
(`0xFF000 - user 536,576 - BT 4,096 - VM 32,768 - area 16,384 - 288 - 383 - 64`, see `sdk/Package.cs`).
The first build of this firmware measured **465,380 bytes**, 11,459 over. To fit:
- the piano code is now compiled inside `app/midi_router.c` (`app/ep_mk1.inc`, `app/ep_layer.inc`),
  a unit that `Build.ps1` already builds with `-Oz` and without LTO. `app/ep_mk1.c` and `app/ep_layer.c`
  are intentionally empty stubs (they replace the old files so nothing is defined twice);
- the 128-voice **DX7 factory bank** (9,913 bytes of data plus its decoder) is replaced by the standard DX7
  "INIT VOICE" in `app/fm_factory.c`. The DX7 engine still plays user banks and SysEx; only its built-in
  voices are gone. Define `FM1_KEEP_FACTORY_DX7` to restore them (and free the space elsewhere).
The build prints `FM1: N bytes app image`; N must be at most 453,921. Sizes were estimated on a PC; the
real figure comes only from the PI32 compiler, so check that line after building.

## Layout
`app/ep_layer.*` (MIDI claim, queues, audio mixing) and `app/ep_mk1.*` (generated from
`mk1-rhodes/src` by `mk1-rhodes/sync_app_core.sh`; the code is in the `.inc` files); five small edits in `app/midi_router.c` and
`app/audio_output.c`. Details of the original plugin's signal path: PATCH_ANALYSIS.md.

## Licenses and credits
SMK37 OPEN: GPL-3.0 with the SDK linking exception (LICENSE.md, THIRD_PARTY.md). `app/ep_layer.*`: same.
DSP core (`mk1-rhodes/src`): BSD-3-Clause. Model design: Miguel "Mike" Moreno, EP-MK1 (BSD-style licence
declared by the author). Not affiliated with or endorsed by M-VAVE or Mike Moreno. See CREDITS.md.
