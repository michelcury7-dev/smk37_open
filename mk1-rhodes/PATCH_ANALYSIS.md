# EP-MK1 v2.3: signal path of one voice (as traced from EP-MK1.pd)

Read from `EP-MK1.pd` (voice subpatch, 32 identical copies) and `EP-MK1.txt`
(Camomile parameter list with defaults). `test/epref.py` is a Python
translation of this graph and is the reference used by the tests.

    note-on (after 2 ms)
      H = half-sine pulse, length = one period (1000/f0 ms), height 2^(-5(1-(vel-1)/100))
      (cos~ of 0.5*ramp+0.75  ==  sin(pi t/T))

    Tone bar     bar  = BPF_constantskirt(H + noteoffPulse, f0, Q=1000)   (Q=10 after note-off)
                 [peak gain = Q; level comes out pitch-flat]
    Tine         tin  = BPF_cs(HPF(H,2000Hz), 7*f0, Q=500) + BPF_cs(HPF(H,2000Hz), 20*f0, Q=500)
    Pickup       pin  = LPF(H*1.41 + 0.708*bar, 1000Hz)*5.62 + tin*0.089
                 t    = hv.tanh(pin)                    (clip +-3, x(27+x^2)/(27+9x^2))
                 y    = (2^(S*t) - 1) / 2^S , S = 5.62  (15 dB): strongly asymmetric
                 pick = HPF( 0.5*y + 0.355*y^4 , f0 )   (the "buzz" term)
    Voice out    = 0.0316*H + pick + 0.708*0.5*bar + 0.0316*tin
    Master       (sum of voices)/2 -> tremolo (3 Hz, -9 dB, default ON) -> master level -> hv.tanh

All HPF/LPF are RBJ biquads with Q = 0.404061.
Note-off: bar Q switches to "Tone Bar Release" and a half-sine impulse at
-36 dB is added to the bar input.

Consequences for the sound
- Decay comes from a constant Q, so decay time ~ 1/f0: high notes die much faster.
- Velocity only scales H, but H goes through tanh + the exponential shaper, so
  harder notes get far more harmonics ("bark").
- Tines at 7x/20x are excited by the high-passed half-sine and sit behind the
  pickup distortion; they are quiet in the direct path (-30 dB).

## Sample-rate quirk of the original plugin (confirmed with recordings)
`hz2rad` (inside the resonator) and the `highpass~`/`lowpass~` abstractions read
`samplerate~` once, at `loadbang`. If the host later runs at 48 kHz while the
patch was loaded for 44.1 kHz, every frequency in the voice is scaled by
48000/44100 = 1.0884: the whole instrument sounds 1.5 semitones sharp (users
compensate with Base Frequency 405 Hz), the hammer is 8.8% longer than one
period, and the fixed cutoffs (pickup LPF 1000 Hz, tine HPF 2000 Hz) are really
1088 and 2177 Hz. The C core exposes this as `plugin_ratio` (default 1.0884, as
heard in the recordings; 1.0 = as designed) and `base_hz`.

Not implemented in the C core: scale/tuning tables ("Text Scale", base
frequency, divisions), exact tremolo LFO shape/"Tremolo Shape" (a sine is used),
the 1 ms amplitude-reset gate (click avoidance), pedal logic beyond hold/release.
