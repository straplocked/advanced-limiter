# UI Architecture

## Layout

The UI uses a fixed-ratio resizable layout with the following structure:

```
┌──────────────────────────────────────────────────────┐
│  HeaderToolbar (40 px)                               │
│  Title | Undo/Redo | A/B | Presets | Bypass Delta MIDI View│
├──────┬───────────────────────────────────┬───────────┤
│Input │                                   │ Level     │
│Gain  │  LimiterDisplay                   │ Meter     │
│Strip │  (scrolling waveform)             │ Component │
│(50px)│                                   │ (110px)   │
│      │  ┌──────────────────────────────┐ │           │
│      │  │ LoudnessPanel (33px overlay) │ │           │
│      │  └──────────────────────────────┘ │           │
├──────┴───────────────────────────────────┴───────────┤
│  BottomControlStrip (154 px)                         │
│  Row 1: Style | LA | Atk | Rel | TLink | RLink | Out│
│  Row 2: [TP DC UG Aud SC]  |  [Dither | Combos]     │
└──────────────────────────────────────────────────────┘
```

Default size: 1056 x 726 px. Resizable from 946x545 to 3840x2160 at 100 %; the size is saved with the session.

### Window and text size

The **View** button in the header opens the sizes of the window (Mini view, Small, Medium, Large, Fill the screen) and **Text and controls**,
which draws everything bigger, from 100 to 200 %, in the same layout.

- The window size is saved with the session. The text size is one setting for all Advanced plugins
  on this computer; windows that are already open follow when they are opened again.
- A size that would not fit on the screen is greyed out. On a smaller screen the window opens with
  the largest one that fits, and the setting stays.

![The View menu, and the window with bigger text and controls](images/text-size.png)

## Components

### HeaderToolbar
Top bar with plugin title, preset navigation (prev/next/name/save), undo/redo, A/B comparison with copy, bypass, delta listen, MIDI learn and the View menu (mini view, window sizes, text size). The save menu holds copy/paste, default settings and the output lock.

### InputGainStrip
Narrow vertical strip on the left side spanning the display height. Contains a `LinearVertical` slider attached to Input Gain (-30 to +30 dB), with a "GAIN" label and dB value readout. Custom `drawLinearSlider` rendering with orange fill from center (0 dB) to current position.

### LimiterDisplay
Scrolling input level (green), output level (lime) and gain reduction (orange, from the top down) with a dB grid, the ceiling and labels at the deepest gain reductions. Each mode shows a fixed time range at any window size; Infinite shows everything since the last reset. With the Loudness meter scale it also draws the loudness over time and the target.

### LevelMeterComponent
Input and output bars with peak (dark) and RMS (bright), held peaks and gain reduction. Surround shows one bar per output channel. With the Loudness scale: a large readout, a momentary or short-term bar around the target, and the output bars. Click the readouts to reset the highest values; TP switches true-peak metering.

![Loudness scale](images/loudness-scale.png)

### CompactMeters
Gain reduction, output and loudness in the mini view (View menu).

![Mini view](images/compact-mode.png)

### LoudnessPanel
Semi-transparent overlay at the bottom of the display showing Momentary (M), Short-term (S), Integrated (I) LUFS, LRA, GR statistics, the clip count and the maximum true peak (TP, BS.1770-4, since the last reset; red when above the ceiling). Then the loudness target section:

- **Target label** (click it to choose: Off, EBU R128 -23, Apple Music -16, Spotify/YouTube -14, ATSC A/85 -24, CD / club -9, Custom). It turns yellow, with a `!`, when the output ceiling is above the chosen spec's true-peak maximum.
- **Target bar** (target -12 LU to +6 LU): short-term loudness fill, integrated loudness tick (orange), white target marker. Colour: green within 1 LU of the target, red above, blue below.
- **Gain to target**: the Input Gain change that would bring the integrated loudness to the target. Exact while the limiter is not limiting; shown as `>=` (or `<=` when turning down) while it is (part of any gain change is absorbed by the gain reduction).

Hold stops the loudness measurement, Rst clears the loudness, true-peak and GR statistics.

### BottomControlStrip
Two-row control panel:
- **Row 1** (large knobs): Style combo, Lookahead, Attack, Release, Transient Link, Release Link, Output Level knobs, Display combo. Surround layouts add Trans All, Rel All and the C and LFE switches

![Surround linking](images/surround-link.png)

- **Row 2** (compact): Toggle buttons (TP, DC, UG, Aud, SC) left-aligned, dither controls and combos (Bits, Shape, OS, Meter) on the right

### PresetBrowserPanel
Overlay panel on the right side of the display. Search box, category dropdown filter, favorites toggle, scrollable list with name/category/tags, heart icons for favorites, context menu for favorite/delete, keyboard support (ESC/Enter).

### HelpOverlay
Transparent overlay covering the entire editor. Monitors mouse hover on components with IDs, shows contextual help text after 800ms delay in a frosted-glass tooltip. Help text stored in `HelpTextDatabase`.

## Look and Feel

`AdvancedLimiterLookAndFeel` provides custom rendering for:

- **Rotary sliders**: Gradient body, rim highlight, track arc, orange value arc, pointer dot, notch marks
- **Linear sliders**: Dark groove, orange fill from 0 dB center, bright thumb line, dB tick marks
- **Buttons**: Gradient background with 3D bevel, hover/press states
- **Combo boxes**: Gradient background with arrow indicator
- **Icon buttons**: Custom vector drawing for triangles, save, undo, redo, heart icons

## Colour Palette

Defined in `ColourPalette.h`:

| Colour | Usage |
|--------|-------|
| Orange (`#ff6633`) | Gain reduction, knob indicator, accent |
| Green (`#3a9a3a`) | Input level |
| Lime (`#7aff3a`) | Output level |
| Red (`#ff4444`) | Ceiling line, true peak marker |
| Yellow (`#ffcc00`) | GR peak labels |
| Blue (`#44aaff`) | Loudness target |
| Dark backgrounds | `#040408` to `#0e0e18` |

## Font System

Two typefaces loaded from binary data:
- **Space Grotesk** (body text, bold): Used for labels, values, buttons
- **Audiowide** (title): Used for plugin title

All fonts are scaled by `Fonts::kScale = 1.1f` for readability.
