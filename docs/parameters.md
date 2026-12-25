# Parameters

Advanced Limiter has 34 automatable parameters managed through JUCE's `AudioProcessorValueTreeState`.

## Parameter Table

| ID | Name | Type | Range | Default | Unit |
|----|------|------|-------|---------|------|
| `input_gain` | Input Gain | Float | -30 to +30 | 0.0 | dB |
| `output_level` | Output Level | Float | -30 to 0 | -0.3 | dB |
| `limiter_style` | Limiter Style | Choice | 0-7 | 0 | -- |
| `lookahead` | Lookahead | Float | 0.05 to 5.0 | 2.0 | ms |
| `attack` | Attack | Float | 0.01 to 10.0 | 0.1 | ms |
| `release` | Release | Float | 10 to 1000 | 100 | ms |
| `transient_link` | Transient Link | Float | 0 to 100 | 100 | % |
| `release_link` | Release Link | Float | 0 to 100 | 100 | % |
| `true_peak` | True Peak | Bool | off/on | on | -- |
| `dc_filter` | DC Filter | Bool | off/on | off | -- |
| `dither_on` | Dither | Bool | off/on | off | -- |
| `dither_bits` | Dither Bits | Choice | 0-4 | 0 | -- |
| `noise_shape` | Noise Shape | Choice | 0-3 | 0 | -- |
| `oversample` | Oversample | Choice | 0-5 | 0 | -- |
| `sc_external` | SC External | Bool | off/on | off | -- |
| `unity_gain` | Unity Gain | Bool | off/on | off | -- |
| `audition` | Audition | Bool | off/on | off | -- |
| `delta` | Delta | Bool | off/on | off | -- |
| `display_mode` | Display Mode | Choice | 0-4 | 1 | -- |
| `meter_scale` | Meter Scale | Choice | 0-5 | 1 | -- |
| `loudness_target` | Loudness Target | Choice | 0-4 | 0 | -- |
| `loudness_time` | Loudness Time | Choice | 0-2 | 0 | -- |
| `bypass` | Bypass | Bool | off/on | off | -- |
| `channel_mode` | Channel Mode | Choice | L/R, M/S | L/R | -- |
| `transient_link_all` | Transient Link All | Float | 0 to 100 | 100 | % |
| `release_link_all` | Release Link All | Float | 0 to 100 | 100 | % |
| `link_centre` | Link Centre | Bool | off/on | off | -- |
| `link_lfe` | Link LFE | Bool | off/on | on | -- |
| `tp_metering` | True Peak Metering | Bool | off/on | on | -- |
| `loudness_custom` | Custom Loudness Target | Float | -36 to -5 | -14 | LUFS |
| `loudness_scale` | Loudness Scale | Choice | +9, +18 LU | +9 | -- |
| `loudness_relative` | Relative Loudness | Bool | LUFS/LU | LUFS | -- |
| `loudness_auto_reset` | Loudness Auto Reset | Bool | off/on | off | -- |
| `compact_mode` | Mini View | Bool | off/on | off | -- |

The surround linking parameters have no effect in mono and stereo. Presets
leave the monitoring, metering, view, oversampling, dither and sidechain switch
parameters alone (`isGlobal` in `PresetManager.cpp`).

## Choice Parameter Values

### Limiter Style (`limiter_style`)

| Value | Name | Description |
|-------|------|-------------|
| 0 | Transparent | Clean, neutral limiting |
| 1 | Punchy | Fast attack, transient-preserving |
| 2 | Dynamic | Program-dependent release |
| 3 | Allround | Balanced general-purpose |
| 4 | Modern | Short lookahead, moderate clipping |
| 5 | Aggressive | Very fast, hard clipping |
| 6 | Bus | Long lookahead, gentle limiting |
| 7 | Safe | Maximum lookahead, ultra-transparent |

### Dither Bits (`dither_bits`)

| Value | Name |
|-------|------|
| 0 | 16 bit |
| 1 | 18 bit |
| 2 | 20 bit |
| 3 | 22 bit |
| 4 | 24 bit |

### Noise Shape (`noise_shape`)

| Value | Name | Description |
|-------|------|-------------|
| 0 | Off | No noise shaping |
| 1 | Basic | First-order noise shaping |
| 2 | Optimized | 3-tap E-weighted (Wannamaker) |
| 3 | Weighted | 5-tap E-weighted (Wannamaker) |

### Oversample (`oversample`)

| Value | Name |
|-------|------|
| 0 | 1x |
| 1 | 2x |
| 2 | 4x |
| 3 | 8x |
| 4 | 16x |
| 5 | 32x |

### Display Mode (`display_mode`)

| Value | Name | Description |
|-------|------|-------------|
@@MODES@@

### Meter Scale (`meter_scale`)

| Value | Name |
|-------|------|
| 0 | 16 dB |
| 1 | 32 dB |
| 2 | 48 dB |
| 3 | K-12 |
| 4 | K-14 |
| 5 | K-20 |
| 6 | Loudness |

The K scales put their 0 at -12, -14 or -20 dBFS.

### Loudness Target (`loudness_target`)

| Value | Name | Delivery true-peak max |
|-------|------|------|
| 0 | Off | -- |
| 1 | -23 LUFS (EBU R128) | -1 dBTP |
| 2 | -16 LUFS (Apple Music) | -1 dBTP |
| 3 | -14 LUFS (Spotify / YouTube) | -1 dBTP |
| 4 | -24 LKFS (ATSC A/85) | -2 dBTP |
| 5 | -9 LUFS (CD / club) | -0.1 dBTP |
| 6 | Custom (`loudness_custom`) | -1 dBTP |

The table lives in `source/metering/LoudnessTargets.h`. Its order is saved
state (APVTS stores the choice index), so new targets are only ever appended.

## Parameter Architecture

Parameters flow through the system as follows:

1. **APVTS** stores authoritative parameter values and handles host automation
2. **LimiterParameterAttachment** loads all parameter values into a `LimiterParameters` struct using `std::atomic<float>*` pointers (lock-free)
3. **LimiterEngine::updateParameters()** reads the struct on the audio thread
4. UI components use APVTS attachments (`SliderAttachment`, `ComboBoxAttachment`, `ButtonAttachment`) for bidirectional binding
