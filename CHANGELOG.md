# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/), and this project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- **All** button: the Advanced plugins of every track in one window. Change, bypass, copy and load presets on any of them from here, and select several to move a control on all of them. See [All plugins in one window](https://github.com/straplocked/pfs-core/blob/main/docs/all-plugins.md)
- Presets can be switched by MIDI program change (VST3 and CLAP): turn it on in the preset menu. Presets saved in the category "Programs" make up your own numbered list
- 45 factory presets sorted by what you put them on: vocals, talk and comedy, drums, guitars, bass, keys and synths, jams, buses, mastering. Each has a hint that says what to adjust first
- User presets: save, overwrite and rename with your own categories; export one, all or the current settings to a single file; import by dragging files or folders onto the plugin
- The preset name shows when a setting has changed since loading, and is kept with the session
- Shares its track's spectrum with Advanced EQ and Advanced MB, so their Clashes panel can show where tracks get in each other's way
- Surround linking: Trans All and Rel All set how far the channel pairs follow each other, C joins the centre to the front pair, LFE links the subwoofer channel
- Channel layouts up to 9.1.6 (5.x.2/4, 7.x.2/4/6, 9.x.4/6), and a sidechain input as wide as the main one
- 32x oversampling
- Loudness meter scale: large readout, momentary or short-term bar, +9/+18 range, LUFS or LU, loudness history in the display
- Custom loudness target, -9 LUFS (CD / club) target, Hold, reset when playback starts, highest momentary and short-term values
- Peak and RMS bars per output channel, true-peak metering on/off, K-12/K-14/K-20 scales with their 0 at the reference level
- Infinite display mode shows the whole pass; every mode shows a fixed time range
- Mini view, window sizes, fill screen; the window size is saved with the session
- Bypass button, output lock for presets, copy/paste settings, default settings for new instances
- Knobs: double-click to reset, type a value, Shift for fine moves, Alt-drag Output to move Input Gain the other way, MIDI learn on right-click

### Changed
- Open source release under GPL-3.0-or-later
- Presets leave metering, monitoring, oversampling, dither and the sidechain switch as they are
- Undo covers what the user changes, not host automation

### Fixed
- Short peaks between two screen updates were missing from the meters and the display
- Display mode Off also stopped the meters
- A/B copy went the wrong way while B was active, and A/B was not saved with the session

## [0.1.0] - 2026-02-12

### Added
- 8 limiter styles: Transparent, Punchy, Dynamic, Allround, Modern, Aggressive, Bus, Safe
- True peak limiting with 4x oversampled inter-sample peak detection
- Lookahead up to 5 ms with automatic latency compensation
- Input gain vertical fader (-30 to +30 dB) and output level/ceiling control (-30 to 0 dB)
- Stereo channel linking with independent Transient Link and Release Link (0-100%)
- Oversampling up to 32x (1x, 2x, 4x, 8x, 16x, 32x)
- Dithering with target bit depth (16/18/20/22/24) and noise shaping (Off, Basic, Optimized, Weighted)
- DC filter (5 Hz high-pass)
- Loudness metering: Momentary, Short-term, Integrated LUFS, and LRA per EBU R128
- Loudness target indicators (-23, -16, -14 LUFS)
- Real-time scrolling waveform display with input, output, and gain reduction
- 5 display modes and 6 meter scales (including K-system)
- Level meters with peak hold and true peak markers
- Undo/redo with full parameter history
- A/B comparison with instant parameter snapshot switching
- Delta listen mode
- Unity gain monitoring mode
- Audition mode for hearing limited signal
- External sidechain input
- MIDI learn for continuous parameters
- 16 factory presets across Mastering, Mixing, Broadcast, and Creative categories
- Preset browser with search, category filter, and favorites
- Hover help tooltips for all controls
- 23 automatable parameters
- VST3, AU, and Standalone formats (CLAP and AAX optional)

[Unreleased]: https://github.com/straplocked/advanced-limiter/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/straplocked/advanced-limiter/releases/tag/v0.1.0
