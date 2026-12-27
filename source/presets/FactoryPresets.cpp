/*
 * Advanced Limiter - Open-source brickwall limiter plugin
 * Copyright (C) 2024-2026 Advanced Limiter contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "FactoryPresets.h"
#include "../parameters/ParameterIDs.h"

namespace
{

enum Style { Transparent, Punchy, Dynamic, Allround, Modern, Aggressive, Bus, Safe };   // order of getStyleNames()

struct Settings
{
    float input = 0, ceiling = -0.3f;
    Style style = Modern;
    float lookahead = 2, attack = 0.1f, release = 100;
    float transientLink = 100, releaseLink = 100;
    bool truePeak = true;
};

} // namespace

std::vector<pfs::Preset> FactoryPresets::getAll()
{
    std::vector<pfs::Preset> presets;
    auto add = [&presets] (const char* name, const char* category, const char* hint, const Settings& s)
    {
        presets.push_back ({ name, category, hint, true, {},
            { { ParamIDs::kInputGain, s.input }, { ParamIDs::kOutputLevel, s.ceiling }, { ParamIDs::kLimiterStyle, (float) s.style },
              { ParamIDs::kLookahead, s.lookahead }, { ParamIDs::kAttack, s.attack }, { ParamIDs::kRelease, s.release },
              { ParamIDs::kTransientLink, s.transientLink }, { ParamIDs::kReleaseLink, s.releaseLink },
              { ParamIDs::kTruePeak, s.truePeak ? 1.0f : 0.0f } } });
    };

    add ("Mastering Transparent", "Mastering", "Raise the input until the loudest parts lose 1 to 3 dB.",
         { .style = Transparent, .release = 150 });
    add ("Mastering Loud", "Mastering", "For modern, dense masters. Raise the input to taste.",
         { .ceiling = -0.1f, .lookahead = 1, .attack = 0.05f, .release = 80 });
    add ("Mastering Safe", "Mastering", "Slow and careful, for acoustic and dynamic music.",
         { .ceiling = -0.5f, .style = Safe, .lookahead = 3, .attack = 0.2f, .release = 200 });
    add ("Mastering Punchy", "Mastering", "Keeps the drums in front.",
         { .style = Punchy, .lookahead = 1.5f, .attack = 0.08f, .releaseLink = 80 });
    add ("Mix Bus Glue", "Buses", "Catches the last peaks of a mix and rounds them off.",
         { .ceiling = -0.5f, .style = Bus, .lookahead = 3, .attack = 0.5f, .release = 200 });
    add ("Vocal Limiter", "Vocals", "After a compressor: stops the odd shout.",
         { .ceiling = -1, .style = Allround, .attack = 0.2f, .release = 150 });
    add ("Drum Limiter", "Drums", "Shaves the spikes so the drums can be turned up.",
         { .style = Aggressive, .lookahead = 0.5f, .attack = 0.02f, .release = 50, .transientLink = 50, .releaseLink = 50 });
    add ("Bass Limiter", "Bass", "Keeps every note at the same height.",
         { .ceiling = -0.5f, .style = Dynamic, .release = 120 });
    add ("EBU R128", "Broadcast & Streaming", "For broadcast at -23 LUFS. Watch the loudness panel and set the level with the input.",
         { .ceiling = -1, .style = Transparent, .release = 200 });
    add ("Podcast", "Talk & Comedy", "Raise the input until the panel shows about -16 LUFS.",
         { .ceiling = -1, .style = Allround, .attack = 0.15f, .release = 150 });
    add ("Streaming -14 LUFS", "Broadcast & Streaming", "Ceiling at -1 dB for Spotify, YouTube and others. Raise the input to about -14 LUFS.",
         { .ceiling = -1, .lookahead = 1.5f });
    add ("Film -23 LUFS", "Broadcast & Streaming", "Dialogue and film sound.",
         { .ceiling = -1, .style = Safe, .lookahead = 3, .attack = 0.2f, .release = 250 });
    add ("Brick Wall", "Creative", "As fast as it gets. Rough on purpose.",
         { .ceiling = 0, .style = Aggressive, .lookahead = 0.1f, .attack = 0.01f, .release = 30, .truePeak = false });
    add ("Pumping", "Creative", "The level breathes with the peaks. Raise the input.",
         { .style = Punchy, .lookahead = 0.5f, .attack = 0.05f, .release = 30, .releaseLink = 50 });
    add ("Saturator", "Creative", "Limiting so fast that it distorts. Raise the input for more.",
         { .input = 6, .style = Aggressive, .lookahead = 0.3f, .attack = 0.02f, .release = 40, .truePeak = false });
    add ("Soft Clip", "Creative", "Rounded peaks, a little louder.",
         { .input = 3, .ceiling = -0.5f, .lookahead = 1, .release = 80 });

    //==========================================================================
    // Vocals
    add ("Vocal Peak Catch", "Vocals", "Only the odd plosive or shout. Leave the input alone.",
         { .ceiling = -3, .style = Transparent, .release = 120 });
    add ("Vocal Loud And Flat", "Vocals", "Pop and rap: 3 to 5 dB off every peak.",
         { .input = 5, .ceiling = -2, .style = Allround, .lookahead = 1.5f, .release = 70 });

    //==========================================================================
    // Drums
    add ("E-Drums Peak Trim", "Drums", "Cuts the spikes of sampled hits by a few dB so the kit can come up.",
         { .input = 4, .ceiling = -1, .style = Punchy, .lookahead = 0.5f, .attack = 0.05f, .release = 40 });
    add ("Kick And Snare Shave", "Drums", "Fast and nearly invisible. Raise the input for more.",
         { .input = 3, .ceiling = -1, .style = Transparent, .lookahead = 0.3f, .attack = 0.02f, .release = 30 });
    add ("Drum Room Smash", "Drums", "Room mics or a parallel copy, squeezed hard.",
         { .input = 14, .ceiling = -3, .style = Aggressive, .lookahead = 0.3f, .attack = 0.05f, .release = 150 });

    //==========================================================================
    // Guitars and bass
    add ("Guitar Solo Stay There", "Guitars", "Keeps a lead on one level.",
         { .input = 4, .ceiling = -3, .style = Allround, .release = 150 });
    add ("Acoustic Hard Strums", "Guitars", "Takes the top off the loudest strums only.",
         { .ceiling = -3, .style = Dynamic, .lookahead = 1.5f, .release = 90 });
    add ("Bass Rock Solid", "Bass", "Slow release, so low notes stay clean.",
         { .input = 5, .ceiling = -2, .style = Safe, .lookahead = 3, .attack = 0.5f, .release = 250 });
    add ("Bass Slap Tamer", "Bass", "Stops the pops, leaves the rest.",
         { .input = 2, .ceiling = -2, .style = Punchy, .lookahead = 1, .release = 80 });

    //==========================================================================
    // Keys and synths
    add ("Synth Sweep Guard", "Keys & Synths", "A ceiling for filter sweeps and resonance.",
         { .ceiling = -4, .style = Transparent, .lookahead = 3, .release = 200 });
    add ("Synth Bass Loud", "Keys & Synths", "Dense, without rattling on low notes.",
         { .input = 6, .ceiling = -1, .style = Bus, .lookahead = 3, .attack = 0.5f, .release = 180 });

    //==========================================================================
    // Buses
    add ("Drum Bus Louder", "Buses", "Whole kit up, transients still in front.",
         { .input = 4, .ceiling = -1, .style = Punchy, .lookahead = 1, .release = 60, .transientLink = 70, .releaseLink = 70 });
    add ("Vocal Bus Ceiling", "Buses", "All voices together, never over the top.",
         { .input = 2, .ceiling = -2, .style = Allround, .release = 120 });

    //==========================================================================
    // Jams
    add ("Jam Mix For The Band", "Jams", "Loud enough for phones and cars, for a rough mix to send around.",
         { .input = 6, .ceiling = -1, .style = Allround, .release = 120 });
    add ("Jam Recording Safety", "Jams", "On the master while you record: nothing clips, nothing changes until it has to.",
         { .ceiling = -1, .style = Safe, .lookahead = 3, .release = 200 });
    add ("Jam Quiet Recording Up", "Jams", "For a take recorded far too low. Lower the input if it pumps.",
         { .input = 14, .ceiling = -1, .style = Dynamic, .lookahead = 3, .release = 200 });

    //==========================================================================
    // Talk and comedy
    add ("Comedy Bit Even", "Talk & Comedy", "Laughs and shouts stay under the ceiling, the talking comes up.",
         { .input = 6, .ceiling = -1, .style = Dynamic, .lookahead = 3, .attack = 0.2f, .release = 200 });
    add ("Talk Safety", "Talk & Comedy", "For an open mic between songs.",
         { .input = 2, .ceiling = -3, .style = Safe, .lookahead = 2.5f, .release = 200 });

    //==========================================================================
    // Live
    add ("PA Speaker Guard", "Live", "Last in the chain to the PA. The ceiling is low on purpose; raise it with your ears protected.",
         { .ceiling = -6, .style = Safe, .lookahead = 1, .release = 250 });
    add ("Headphone Guard", "Live", "Stops loud surprises in headphone mixes, with very little delay.",
         { .ceiling = -9, .style = Safe, .lookahead = 0.5f, .release = 200 });
    add ("Live Stream", "Live", "For streaming video of a session. Raise the input to about -14 LUFS.",
         { .input = 4, .ceiling = -1, .style = Modern, .release = 150 });

    //==========================================================================
    // Mastering
    add ("Mastering Jam Release", "Mastering", "Keeps the life in a jam. Raise the input until the panel shows about -14 LUFS.",
         { .input = 3, .ceiling = -1, .style = Dynamic, .lookahead = 2.5f, .release = 180, .transientLink = 80, .releaseLink = 80 });
    add ("Mastering Rock", "Mastering", "Loud guitars, drums on top.",
         { .input = 4, .ceiling = -1, .style = Punchy, .lookahead = 1.5f, .release = 90, .transientLink = 80 });
    add ("Mastering Electronic", "Mastering", "Dense and steady, with a solid low end.",
         { .input = 6, .ceiling = -0.8f, .style = Modern, .lookahead = 1.5f, .release = 60 });
    add ("Mastering Wide", "Mastering", "Left and right move on their own, which keeps the picture open.",
         { .input = 3, .ceiling = -1, .style = Modern, .release = 120, .transientLink = 40, .releaseLink = 40 });
    add ("Mastering Album Quiet", "Mastering", "For soft songs next to loud ones: only the highest peaks.",
         { .ceiling = -1, .style = Transparent, .lookahead = 4, .attack = 0.3f, .release = 300 });
    add ("Mastering Vinyl Prep", "Mastering", "Leaves headroom and avoids hard edges. The cutting engineer does the rest.",
         { .ceiling = -3, .style = Safe, .lookahead = 4, .attack = 0.5f, .release = 300 });

    //==========================================================================
    // Creative
    add ("Trash Compactor", "Creative", "Far too much, far too fast.",
         { .input = 20, .ceiling = -4, .style = Aggressive, .lookahead = 0.05f, .attack = 0.01f, .release = 10, .truePeak = false });
    add ("Breathing Room", "Creative", "Long release: everything sinks after each hit and swells back.",
         { .input = 12, .ceiling = -4, .style = Bus, .lookahead = 1, .attack = 0.05f, .release = 600 });

    return presets;
}
