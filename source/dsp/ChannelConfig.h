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
 * Channel layouts. The limiter runs on up to kMaxChannels channels (9.1.6):
 * every channel is limited with linked detection (the Transient / Release
 * Link controls apply across all channels; at 100 % every channel gets the
 * same gain, which keeps the surround image stable). Mid/Side only applies to
 * stereo.
 */
namespace ChannelConfig
{
    inline constexpr int kMaxChannels = 16;

    using Weights = std::array<float, kMaxChannels>;

    /** ITU-R BS.1770-4 channel weights (power) for loudness: 0 for the LFE,
        1.41 (+1.5 dB) for surround channels at 60..120 degrees azimuth
        (5.1 Ls/Rs, 7.1 side surrounds, 9.1 wides), 1.0 for everything else. Mono is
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
            const auto type = layout.getTypeOfChannel (i);
            const bool isLFE = type == CT::LFE || type == CT::LFE2;
            const bool isAtTheSide = type == CT::leftSurround || type == CT::rightSurround
                                  || type == CT::leftSurroundSide || type == CT::rightSurroundSide
                                  || type == CT::wideLeft || type == CT::wideRight;
            w[(size_t) i] = isLFE ? 0.0f : isAtTheSide ? 1.41f : 1.0f;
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
            case 12: return juce::AudioChannelSet::create7point1point4();
            case 16: return juce::AudioChannelSet::create9point1point6();
            default: return juce::AudioChannelSet::discreteChannels (std::clamp (numChannels, 1, kMaxChannels));
        }
    }

    /** Main-bus layouts the plugin accepts (input == output). */
    inline bool isSupported (const juce::AudioChannelSet& set)
    {
        using Set = juce::AudioChannelSet;
        for (const auto& supported : { Set::mono(), Set::stereo(), Set::createLCR(), Set::quadraphonic(),
                                       Set::create5point0(), Set::create5point1(), Set::create7point0(), Set::create7point1(),
                                       Set::create5point0point2(), Set::create5point1point2(),
                                       Set::create5point0point4(), Set::create5point1point4(),
                                       Set::create7point0point2(), Set::create7point1point2(),
                                       Set::create7point0point4(), Set::create7point1point4(),
                                       Set::create7point0point6(), Set::create7point1point6(),
                                       Set::create9point0point4(), Set::create9point1point4(),
                                       Set::create9point0point6(), Set::create9point1point6(),
                                       Set::create9point0point4ITU(), Set::create9point1point4ITU(),
                                       Set::create9point0point6ITU(), Set::create9point1point6ITU() })
            if (set == supported)
                return true;
        return false;
    }

    /** Which channels share their gain reduction before all of them do: left and
        right of the same place in the room, optionally with the centre channel
        between them. */
    struct LinkGroups
    {
        std::array<int, kMaxChannels> group {};     // channels with the same number form a group
        std::array<bool, kMaxChannels> isLFE {};
        bool hasLFE = false, hasCentre = false;
    };

    inline LinkGroups linkGroups (const juce::AudioChannelSet& layout, bool linkCentre)
    {
        using CT = juce::AudioChannelSet::ChannelType;
        static constexpr CT pairs[][2] = {
            { CT::left, CT::right },                           { CT::leftSurround, CT::rightSurround },
            { CT::leftSurroundSide, CT::rightSurroundSide },   { CT::leftSurroundRear, CT::rightSurroundRear },
            { CT::leftCentre, CT::rightCentre },               { CT::wideLeft, CT::wideRight },
            { CT::topFrontLeft, CT::topFrontRight },           { CT::topSideLeft, CT::topSideRight },
            { CT::topRearLeft, CT::topRearRight } };

        LinkGroups result;
        const int n = std::min (layout.size(), kMaxChannels);
        for (int ch = 0; ch < n; ++ch)
        {
            const auto type = layout.getTypeOfChannel (ch);
            auto partner = CT::unknown;
            for (const auto& pair : pairs)
                for (int side = 0; side < 2; ++side)
                    if (type == pair[side])
                        partner = pair[1 - side];

            if (n > 2 && type == CT::centre)
            {
                result.hasCentre = true;
                partner = linkCentre ? CT::left : CT::unknown;
            }
            else if (type == CT::centreSurround)
            {
                result.hasCentre = true;
                partner = linkCentre ? CT::leftSurround : CT::unknown;
            }
            else if (type == CT::LFE || type == CT::LFE2)
            {
                result.isLFE[(size_t) ch] = result.hasLFE = true;
            }

            // A group is named after its first channel
            const int other = partner == CT::unknown ? -1 : layout.getChannelIndexForType (partner);
            result.group[(size_t) ch] = other < 0 ? ch : std::min (ch, other);
        }
        return result;
    }
}
