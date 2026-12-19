# Validation against recordings of the real EP-MK1 plugin

Recordings supplied by the project owner: 3 notes (MIDI 48, 72, 96) at nominal
velocities 30 and 120, plus three chords. Plugin at 48 kHz, Base Frequency 405 Hz,
tremolo off, exported as 24-bit 44.1 kHz. Not redistributed here.

## Single notes: C engine (`ep_mk1.c`, 44.1 kHz) vs recording
Command: `make test-rec REC=<dir>`

| note | velocity | peak | envelope (max) | partials (max, > -70 dB) |
|---|---|---|---|---|
| 48 | 30 | 0.00 dB | 0.02 dB | 0.01 dB |
| 48 | 120 | 0.00 dB | 0.04 dB | 0.04 dB |
| 72 | 22 | 0.00 dB | 0.03 dB | 0.01 dB |
| 72 | 112 | 0.01 dB | 0.02 dB | 0.02 dB |
| 96 | 30 | 0.28 dB | 0.25 dB | 0.23 dB |
| 96 | 120 | 0.22 dB | 0.25 dB | 0.49 dB |

- The middle note matches only if played at velocity 22/112, i.e. 8 steps below
  the nominal 30/120 (both takes, consistent). Please check the MIDI in the session.
- The pitch of every recorded note, including all chord notes, equals
  405 Hz x 48000/44100 equal temperament within 0.4 cent.

## Chords (65 "VEL")
Notes identified by spectrum matching: (64,67,71,74), (76,79,83,86), (36,43,52,55,59).
With all notes at velocity 65 the match is poor (spectral distance 3.6 to 8 dB and
the recording is 1 to 3 dB quieter). With free per-note velocities (fitted 16 to 67)
the distance drops to 0.7 to 1.2 dB, so the model reproduces the chords, but the
velocities in the session were evidently not all 65. Not confirmed without the MIDI data.

## Not validated
Note-off/release behaviour, sustain pedal, tremolo (recordings had it off), any
non-default parameter, and polyphony above 5 voices.
