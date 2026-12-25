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

#include "TransientStage.h"
#include "ReleaseStage.h"
#include "LimiterStyle.h"
#include "ChannelConfig.h"
#include <array>

class LimiterCore
{
public:
    LimiterCore() = default;

    /** maxDelaySamples: largest lookahead delay (at this core's rate) that will be requested. */
    void prepare (double sampleRate, int maxDelaySamples);
    void reset();

    /** Changes the processing rate (e.g. oversampling factor switch) without
        reallocating. Delays requested later must still fit the prepared maximum. */
    void setSampleRate (double sampleRate);

    /** delaySamples is the lookahead delay at the core's (oversampled) rate.
        Styles scale the detection window, never the delay, so the latency only
        depends on the Lookahead parameter. */
    void updateParameters (int delaySamples, float attackMs, float releaseMs,
                           float transientLink, float releaseLink,
                           float ceilingDB, LimiterStyle style);

    /** Surround: how far the linking reaches. The two link amounts above link
        the channels of a group (left with right); these take it from there (0)
        to all channels (100, the default). The LFE can stay out of it. */
    void setSurroundLink (const ChannelConfig::LinkGroups& groups, float transientAll, float releaseAll, bool linkLFE);

    /** Ceiling only (used for smoothed ceiling moves between parameter updates). */
    void setCeiling (float ceilingDB);

    // Process a block of audio in-place (up to kMaxChannels channels, linked
    // detection across all of them). Returns GR in dB: channel 0 / channel 1
    // for mono and stereo, the deepest of all channels in both for surround.
    // detectData (optional, same layout) drives detection instead of the audio
    // (external sidechain).
    void process (float** channelData, int numChannels, int numSamples,
                  float& grOutL, float& grOutR, const float* const* detectData = nullptr);

    int getLatencySamples() const { return delay; }

    /** At 1x (no oversampling) the style soft clip's distortion is low-passed
        (0.42 fs, 6th-order elliptic) before it is added back, so the clipper
        does not put aliased energy right up to Nyquist, where no practical
        true-peak detector (or DAC) can see the inter-sample peaks it makes.
        The signal below the clip knee is untouched (bit-transparent). */
    void setBandLimitClip (bool shouldBandLimit);

private:
    static constexpr int kMaxChannels = ChannelConfig::kMaxChannels;
    std::array<TransientStage, kMaxChannels> transientStages;
    std::array<ReleaseStage, kMaxChannels> releaseStages;

    double currentSampleRate = 44100.0;
    float ceiling = -0.3f;
    float ceilingLinear = 0.966f;
    float transientLinkAmount = 1.0f;
    float releaseLinkAmount = 1.0f;

    ChannelConfig::LinkGroups linkGroups;
    float transientAllAmount = 1.0f;
    float releaseAllAmount = 1.0f;
    bool lfeLinked = true;
    bool groupedLink = false;       // anything but "all channels alike"
    using Reductions = std::array<float, ChannelConfig::kMaxChannels>;
    void linkInGroups (Reductions& reduction, int numChannels, float amount, float allAmount) const;

    LimiterStyleBehavior styleBehavior = getStyleBehavior (LimiterStyle::Transparent);
    int delay = 0;

    bool bandLimitClip = false;
    struct ClipResidualFilter
    {
        float z1[3] {}, z2[3] {};
        float process (float x) noexcept;
        void reset() noexcept;
    };
    std::array<ClipResidualFilter, kMaxChannels> clipFilters;
};
