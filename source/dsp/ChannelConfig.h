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

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

/**
 * Channel layouts. The limiter runs on up to kMaxChannels channels (7.1.2):
 * every channel is limited with linked detection (the Transient / Release
 * Link controls apply across all channels; at 100 % every channel gets the
 * same gain, which keeps the surround image stable). Mid/Side only applies to
 * stereo.
 */
namespace ChannelConfig
{
    inline constexpr int kMaxChannels = 10;

    using Weights = std::array<float, kMaxChannels>;

    /** ITU-R BS.1770-4 channel weights (power) for loudness: 0 for the LFE,
        1.41 (+1.5 dB) for surround channels at 60..120 degrees azimuth
        (5.1 Ls/Rs, 7.1 side surrounds), 1.0 for everything else. Mono is
        weighted 2.0 (measured as dual mono, as before). */
    inline Weights loudnessWeights (const juce::AudioChannelSet& layout)
    {
        Weights w {};
        const int n = std::min (layout.size(), kMaxChannels);
        if (n == 1)
        {
            w[0] = 2.0f;
            return w;
        }
        for (int i = 0; i < n; ++i)
        {
            using CT = juce::AudioChannelSet::ChannelType;
            switch (layout.getTypeOfChannel (i))
            {
                case CT::LFE:
                case CT::LFE2:
                    w[(size_t) i] = 0.0f; break;
                case CT::leftSurround:
                case CT::rightSurround:
                case CT::leftSurroundSide:
                case CT::rightSurroundSide:
                    w[(size_t) i] = 1.41f; break;
                default:
                    w[(size_t) i] = 1.0f; break;
            }
        }
        return w;
    }

    /** The default layout for a channel count (used when only a count is known). */
    inline juce::AudioChannelSet defaultLayout (int numChannels)
    {
        switch (numChannels)
        {
            case 1:  return juce::AudioChannelSet::mono();
            case 2:  return juce::AudioChannelSet::stereo();
            case 6:  return juce::AudioChannelSet::create5point1();
            case 8:  return juce::AudioChannelSet::create7point1();
            case 10: return juce::AudioChannelSet::create7point1point2();
            default: return juce::AudioChannelSet::discreteChannels (std::clamp (numChannels, 1, kMaxChannels));
        }
    }

    /** Main-bus layouts the plugin accepts (input == output). */
    inline bool isSupported (const juce::AudioChannelSet& set)
    {
        return set == juce::AudioChannelSet::mono()
            || set == juce::AudioChannelSet::stereo()
            || set == juce::AudioChannelSet::createLCR()
            || set == juce::AudioChannelSet::quadraphonic()
            || set == juce::AudioChannelSet::create5point0()
            || set == juce::AudioChannelSet::create5point1()
            || set == juce::AudioChannelSet::create7point0()
            || set == juce::AudioChannelSet::create7point1()
            || set == juce::AudioChannelSet::create7point1point2();
    }
}
