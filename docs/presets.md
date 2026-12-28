# Presets

Advanced Limiter comes with 45 factory presets in 12 categories, and keeps your own next to them.
Click the preset name for the browser: search, categories, favourites, and a hint per preset
that says what to adjust first. `[` and `]` step through the list.

## Your own presets

Everything is in the menu of the save button, and most of it also on a right-click in the browser.

| To | Do this |
|---|---|
| Save | **Save as...**, type a name, pick or type a category |
| Keep a change | **Save "name"**. Saving under a name you already used replaces that preset |
| Rename, delete | right-click the preset in the browser. A deleted preset goes to the trash |
| Share one | right-click, **Export "name"...**. **Export the current settings...** needs no saving first |
| Share or back up all | **Export all my presets...** puts them in one file |
| Import | drag files or folders onto the plugin window, or **Import presets...** |

Importing and exporting never change the sound that is playing. An imported preset never
overwrites one of yours: if the name is taken by a different sound it gets a number, and if
you already have the same sound it is skipped.

The same menu copies all settings to the clipboard, pastes them into another instance, and
makes them the start settings of new instances.

### Files

| Platform | Folder |
|---|---|
| macOS | `~/Library/Application Support/Advanced Limiter/User Presets/` |
| Windows | `%APPDATA%/Advanced Limiter/User Presets/` |
| Linux | `~/.config/Advanced Limiter/User Presets/` |

Each preset is one XML file in the format of the plugin's state. Exported files are JSON and
hold one or many presets with their names and categories. Both can be imported, and so can
older files.

## What a preset changes

A preset sets everything about the sound; what it does not name goes back to its default.
Metering, monitoring, view, oversampling, dither and the external sidechain switch stay as
they are. With "Lock output" (save menu) the input gain and output level stay too.


## Factory presets

### Mastering (10)

| Preset | What it is for |
|---|---|
| Mastering Transparent | Raise the input until the loudest parts lose 1 to 3 dB. |
| Mastering Loud | For modern, dense masters. Raise the input to taste. |
| Mastering Safe | Slow and careful, for acoustic and dynamic music. |
| Mastering Punchy | Keeps the drums in front. |
| Mastering Jam Release | Keeps the life in a jam. Raise the input until the panel shows about -14 LUFS. |
| Mastering Rock | Loud guitars, drums on top. |
| Mastering Electronic | Dense and steady, with a solid low end. |
| Mastering Wide | Left and right move on their own, which keeps the picture open. |
| Mastering Album Quiet | For soft songs next to loud ones: only the highest peaks. |
| Mastering Vinyl Prep | Leaves headroom and avoids hard edges. The cutting engineer does the rest. |

### Buses (3)

| Preset | What it is for |
|---|---|
| Mix Bus Glue | Catches the last peaks of a mix and rounds them off. |
| Drum Bus Louder | Whole kit up, transients still in front. |
| Vocal Bus Ceiling | All voices together, never over the top. |

### Vocals (3)

| Preset | What it is for |
|---|---|
| Vocal Limiter | After a compressor: stops the odd shout. |
| Vocal Peak Catch | Only the odd plosive or shout. Leave the input alone. |
| Vocal Loud And Flat | Pop and rap: 3 to 5 dB off every peak. |

### Drums (4)

| Preset | What it is for |
|---|---|
| Drum Limiter | Shaves the spikes so the drums can be turned up. |
| E-Drums Peak Trim | Cuts the spikes of sampled hits by a few dB so the kit can come up. |
| Kick And Snare Shave | Fast and nearly invisible. Raise the input for more. |
| Drum Room Smash | Room mics or a parallel copy, squeezed hard. |

### Bass (3)

| Preset | What it is for |
|---|---|
| Bass Limiter | Keeps every note at the same height. |
| Bass Rock Solid | Slow release, so low notes stay clean. |
| Bass Slap Tamer | Stops the pops, leaves the rest. |

### Broadcast & Streaming (3)

| Preset | What it is for |
|---|---|
| EBU R128 | For broadcast at -23 LUFS. Watch the loudness panel and set the level with the input. |
| Streaming -14 LUFS | Ceiling at -1 dB for Spotify, YouTube and others. Raise the input to about -14 LUFS. |
| Film -23 LUFS | Dialogue and film sound. |

### Talk & Comedy (3)

| Preset | What it is for |
|---|---|
| Podcast | Raise the input until the panel shows about -16 LUFS. |
| Comedy Bit Even | Laughs and shouts stay under the ceiling, the talking comes up. |
| Talk Safety | For an open mic between songs. |

### Creative (6)

| Preset | What it is for |
|---|---|
| Brick Wall | As fast as it gets. Rough on purpose. |
| Pumping | The level breathes with the peaks. Raise the input. |
| Saturator | Limiting so fast that it distorts. Raise the input for more. |
| Soft Clip | Rounded peaks, a little louder. |
| Trash Compactor | Far too much, far too fast. |
| Breathing Room | Long release: everything sinks after each hit and swells back. |

### Guitars (2)

| Preset | What it is for |
|---|---|
| Guitar Solo Stay There | Keeps a lead on one level. |
| Acoustic Hard Strums | Takes the top off the loudest strums only. |

### Keys & Synths (2)

| Preset | What it is for |
|---|---|
| Synth Sweep Guard | A ceiling for filter sweeps and resonance. |
| Synth Bass Loud | Dense, without rattling on low notes. |

### Jams (3)

| Preset | What it is for |
|---|---|
| Jam Mix For The Band | Loud enough for phones and cars, for a rough mix to send around. |
| Jam Recording Safety | On the master while you record: nothing clips, nothing changes until it has to. |
| Jam Quiet Recording Up | For a take recorded far too low. Lower the input if it pumps. |

### Live (3)

| Preset | What it is for |
|---|---|
| PA Speaker Guard | Last in the chain to the PA. The ceiling is low on purpose; raise it with your ears protected. |
| Headphone Guard | Stops loud surprises in headphone mixes, with very little delay. |
| Live Stream | For streaming video of a session. Raise the input to about -14 LUFS. |

## Switching presets by MIDI

Choose *Load presets by MIDI program change* in the preset menu. The preset browser then shows a number next to each preset that has one, and a MIDI program
change loads it. In Live, that is **Pgm** in a MIDI clip.

- Without your own list, programs 1 to 128 are the first 128 presets, factory presets first.
- To choose what is where, save presets in a category called `Programs`. Program 1 is then the
  first of them by name, so names such as `1 Intro` and `2 Verse` fix the order.
- The change comes a few milliseconds after the message, not on the exact sample, and it is one
  undo step. Bank select is not used.
- It works in VST3 and CLAP. Hosts do not send MIDI to the AU version, because it is registered as
  a plain audio effect. In VST3 the program is a parameter, so sending the same program twice in a
  row does nothing the second time.

## Adding a factory preset

Add it to `source/presets/FactoryPresets.cpp` with a name, a category and a hint, and only the
settings that differ from the defaults:

```cpp
add ("Bass Rock Solid", "Bass", "Slow release, so low notes stay clean.",
     { .input = 5, .ceiling = -2, .style = Safe, .lookahead = 3, .attack = 0.5f, .release = 250 });
```

MIDI program changes pick a preset by its position, so add new ones at the end.

The tests load every factory preset, check that its values are in range and that it survives
saving and loading, and measure how much louder or quieter it makes a signal.
`PFS_LIST_PRESETS=1` prints those level changes.

## Code

`PresetManager` derives from `pfs::PresetLibrary` in `libs/pfs-core`, which does the files,
lists, import and export for all plugins. The plugin only says which parameters belong to the
instance (`isGlobal`) and how old states are upgraded. The menu is `pfs::PresetActions`, the
browser `pfs::PresetBrowserPanel`.
