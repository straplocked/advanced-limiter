# DSP Architecture

## Signal Flow

```
Input Buffer (NaN/Inf -> 0)
  │
  ├── Input Gain (smoothed) ──────────────► dry copy (pre gain: bypass, post gain: delta)
  │
  ├── Mid/Side encode (optional)
  │
  ├── DC Filter (optional, 5 Hz HPF)
  │
  ├── Oversampler up (1x-32x, linear-phase FIR, integer latency)
  │     │
  │     └── LimiterCore (per channel, linked)
  │           ├── TransientStage: lookahead delay + sliding-window minimum
  │           ├── ReleaseStage: attack / hold / release (optional program-dependent)
  │           ├── Channel linking (Transient Link + Release Link)
  │           └── Style soft clip (identity below the knee)
  │
  ├── Oversampler down
  │
  ├── Mid/Side decode (switches sample-accurately after the processing delay)
  │
  ├── TruePeakLimiter: final brickwall stage at the base rate, in L/R
  │     (8x true-peak or sample-peak detection, constant latency)
  │
  ├── Metering (input/output/GR, true peak, EBU R128 loudness, LRA)
  │
  ├── Delta / Audition, Unity Gain (monitoring, smoothed)
  │
  ├── Dither (optional, noise shaping, never over the ceiling)
  │
  └── Bypass crossfade to the latency-aligned dry signal
```

Latency = lookahead + oversampler + final stage, all in base-rate samples.
It is reported in `prepareToPlay` and whenever Lookahead or Oversampling
changes. Styles and True Peak on/off never change the latency.

## Core Algorithms

### Lookahead Limiting

The limiter uses a delay-line based lookahead scheme. The audio is delayed by the lookahead time, while the gain reduction envelope is computed from the non-delayed signal. This allows the limiter to "see" peaks before they arrive and apply smooth gain reduction.

### Gain Reduction

Gain reduction is computed per-sample:

1. **Peak detection**: Absolute sample value is compared against the output ceiling
2. **Required GR**: `max(0, peakDB - ceilingDB)` in dB
3. **TransientStage**: Fast one-pole attack envelope with style-dependent time constant
4. **ReleaseStage**: Release envelope with optional program-dependent adaptive release
5. **Channel linking**: Transient and release GR are blended between each channel's own GR and the deepest GR of all channels, based on the link percentages (stereo). In surround, channels link inside their pair first, then the groups link to each other by Transient/Release Link All; the centre and the LFE are on their own unless switched in

### Style System

Each of the 8 limiter styles is defined by a `LimiterStyleBehavior` struct:

| Field | Description |
|-------|-------------|
| `lookaheadScale` | Detection window as a fraction of the lookahead delay (values > 1 act as 1; the delay itself is never scaled) |
| `attackScale` | Multiplier for user attack setting |
| `releaseScale` | Multiplier for user release setting |
| `transientPreserve` | 0-1, share of a *transient's* gain reduction the core leaves to the fast final stage. Gated by the crest factor of the detect signal (instantaneous level vs 20 ms mean square): none below 3.5 dB crest (sustained material such as a bass note gets the full core GR), the full amount from 6 dB up (drum attacks) |
| `programDepRelease` | Enable program-dependent adaptive release |
| `holdMs` | Hold time before release begins |
| `clipAmount` | 0-1, soft-clip knee: identity below (1 - clipAmount) x ceiling, tanh saturation above |

### True Peak Detection

`TruePeakDetector` is the ITU-R BS.1770-4 Annex 2 4x interpolator (48 taps) and
drives the true-peak meter.

`TruePeakLimiter` is the final brickwall stage. It runs at the base sample rate
after downsampling and M/S decoding, so it limits exactly what leaves the plugin:

- Detection: 8x polyphase Kaiser-windowed sinc (64 taps per phase, flat to
  0.47 fs within 0.01 dB) with parabolic refinement, and never below a BS.1770-4
  reading. Sample-peak mode uses |x| with the same latency.
- Gain: linked (all channels) sliding-window minimum over attack + guard samples,
  10 ms one-pole release, then a 0.5 ms moving average. The signal is delayed so
  every sample and its +-4 neighbours already carry the gain they need.
- Verified offline (tests/TruePeakTests.cpp) against an independent 8x
  reference: the ceiling holds within 0.03 dB on inter-sample-peak torture
  signals for every style, at 1x and 4x, L/R and M/S.
- Clipping styles at 1x: the soft clipper's distortion (clipped - unclipped,
  zero below the knee) passes through a 6th-order elliptic low-pass at 0.42 fs
  before it is added back. Without it the clipper aliased energy right up to
  Nyquist, where the 64-tap detector (and any real DAC filter) is not flat, and
  the strict reference read up to +0.14 dB over the ceiling. Below the knee the
  output is bit-identical; at 2x and above the clipper is unchanged.

### Dithering

The `Dithering` class supports:

- **TPDF dither**: Triangular probability density function noise
- **Noise shaping**: error feedback with the dither inside the loop, NTF(z) = 1 - H(z):
  Basic (first order), Optimized (Wannamaker 3-tap E-weighted), Weighted
  (Wannamaker 5-tap E-weighted). The E-weighted sets are 44.1 kHz designs.
- Dither is the last processing step and is limited to the ceiling (rounded down to the grid).

### Oversampling

The `Oversampler` wraps JUCE's `dsp::Oversampling` with up to 32x oversampling using linear-phase FIR equiripple half-band stages with integer latency, so the plugin latency is exact. All factors are built in `prepare()`; switching never allocates. Higher oversampling reduces aliasing from the nonlinear limiting process.

## Metering

### Level Metering

`LevelMeterData` captures per-frame:
- Peak, 300 ms RMS and true peak per channel, input peaks and gain reduction
- Highest peaks since the last reset

The audio thread also writes one history point per 10 ms to a lock-free FIFO, so
the display never misses a peak between two screen updates.

Data is transferred to the UI via a lock-free `TripleBuffer`.

### Loudness Metering

`LoudnessMeter` implements EBU R128 / ITU-R BS.1770-4:
- K-weighting designed from the BS.1770 analog prototype for the actual sample rate
- Energy accumulated in exact 100 ms sub-blocks (independent of the host block size)
- **Momentary**: 400 ms, **Short-term**: 3 s, updated every 100 ms
- **Integrated**: 400 ms blocks with 75 % overlap, -70 LUFS absolute and -10 LU relative gates, 0.01 LU histogram (constant memory)
- **LRA** (`LoudnessRangeMeter`): EBU Tech 3342, short-term values every 100 ms, -20 LU relative gate, 10th-95th percentile
- Channel weights per BS.1770-4: stereo 1/1; surround channels at 60-120 degrees (5.1 Ls/Rs, 7.1 side surrounds) 1.41 (+1.5 dB); LFE excluded; everything else 1.0. Mono is measured as dual mono (weight 2)
- Verified against EBU Tech 3341 cases 1-4 and Tech 3342 cases 1-4 (tests/LoudnessTests.cpp)

## Channel layouts

Mono, stereo, LCR, quad, 5.x, 7.x and 9.x up to 9.1.6 (input = output;
`ChannelConfig.h`, up to 16 channels). Every stage runs on all channels:
the lookahead core and the final true-peak stage link detection across all
channels (every link amount at 100 % = one gain for every channel, so the
surround image never shifts). The final true-peak stage always applies one gain
to all channels, whatever the link settings are; it only acts on the little the
core leaves over, bypass and delta are latency-aligned per channel,
and dither runs per channel. Mid/Side only applies to stereo. The meters show one bar
per output channel; loudness uses the
BS.1770 surround weights. The external sidechain is mono, stereo
or the main layout; narrower ones repeat across the surround channels.

Verified in tests/SurroundTests.cpp: true-peak ceiling on every channel
(1x and 4x), latency equal to stereo, bit-transparent below the ceiling,
linked ducking, 5.1 loudness weights (L+R -23 dBFS sine = -23 LUFS, Ls+Rs =
-21.5 LUFS, LFE not measured), delta null and bypass alignment in 7.1.

Known limit (all layouts): at 1x, input content between 0.47 fs and Nyquist
(e.g. unfiltered synthetic white noise) is not fully seen by the true-peak
detector; the strict reference can then read up to ~0.25 dB over. Real
recordings have no energy there (converter anti-alias filters). At 2x and above
the oversampler's anti-alias filter removes it.

## Filters

### DCFilter

A simple 5 Hz first-order high-pass filter to remove DC offset that wastes headroom.

### SVFFilter

Cytomic TPT (Topology-Preserving Transform) state-variable filter used internally for various filtering needs.
