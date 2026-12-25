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

#include "LimiterCore.h"
#include <cmath>
#include <algorithm>

namespace
{
    inline float dbToGainFast (float dB) { return std::exp (dB * 0.11512925464970229f); } // ln(10)/20

    /** Soft clipper that is the identity below the knee (so the limiter stays
        bit-transparent when it is not working) and saturates smoothly towards
        1.0 above it. Continuous value and slope at the knee. */
    inline float kneeClip (float x, float knee)
    {
        const float a = std::abs (x);
        if (a <= knee)
            return x;
        const float range = 1.0f - knee;
        const float y = knee + range * std::tanh ((a - knee) / range);
        return std::copysign (y, x);
    }

    // scipy.signal.ellip (6, 0.1, 70, 0.84, output='sos'): passband to
    // 0.42 fs (0.1 dB ripple), >= 70 dB down from 0.455 fs. Normalised, so
    // the same at every sample rate.
    constexpr float kClipSos[3][5] = {
        // b0, b1, b2, a1, a2
        { 0.36974513f, 0.73712216f, 0.36974513f, 0.81534838f, 0.23657264f },
        { 1.0f,        1.95625016f, 1.0f,        1.42188469f, 0.69252196f },
        { 1.0f,        1.92494214f, 1.0f,        1.70689818f, 0.92260820f },
    };
}

float LimiterCore::ClipResidualFilter::process (float x) noexcept
{
    for (int s = 0; s < 3; ++s)
    {
        const auto& c = kClipSos[s];
        const float y = c[0] * x + z1[s];
        z1[s] = c[1] * x - c[3] * y + z2[s];
        z2[s] = c[2] * x - c[4] * y;
        x = y;
    }
    return x;
}

void LimiterCore::ClipResidualFilter::reset() noexcept
{
    for (int s = 0; s < 3; ++s)
        z1[s] = z2[s] = 0.0f;
}

void LimiterCore::setBandLimitClip (bool shouldBandLimit)
{
    if (bandLimitClip != shouldBandLimit)
        for (auto& f : clipFilters)
            f.reset();
    bandLimitClip = shouldBandLimit;
}

void LimiterCore::prepare (double sampleRate, int maxDelaySamples)
{
    currentSampleRate = sampleRate;

    for (auto& ts : transientStages)
        ts.prepare (sampleRate, maxDelaySamples);

    for (auto& rs : releaseStages)
        rs.prepare (sampleRate);

    reset();
}

void LimiterCore::setSampleRate (double sampleRate)
{
    currentSampleRate = sampleRate;
    for (auto& ts : transientStages)
        ts.setSampleRate (sampleRate);
    for (auto& rs : releaseStages)
        rs.prepare (sampleRate);
    reset();
}

void LimiterCore::reset()
{
    for (auto& ts : transientStages)
        ts.reset();

    for (auto& rs : releaseStages)
        rs.reset();

    for (auto& f : clipFilters)
        f.reset();
}

void LimiterCore::updateParameters (int delaySamples, float attackMs, float releaseMs,
                                     float transientLink, float releaseLink,
                                     float ceilingDB, LimiterStyle style)
{
    styleBehavior = getStyleBehavior (style);

    const float scaledAttack = attackMs * styleBehavior.attackScale;
    const float scaledRelease = releaseMs * styleBehavior.releaseScale;

    // The style's lookahead scale shortens the detection window (later, harder
    // attack). Scales above 1 cannot look further ahead than the delay.
    delay = std::max (0, delaySamples);
    const int window = std::max (1, (int) std::lround ((float) (delay + 1) * std::min (1.0f, styleBehavior.lookaheadScale)));

    for (auto& ts : transientStages)
    {
        ts.setLookahead (delay, window);
        ts.setTransientPreserve (styleBehavior.transientPreserve);
    }
    delay = transientStages[0].getDelaySamples();

    for (auto& rs : releaseStages)
    {
        rs.setAttackMs (scaledAttack);
        rs.setReleaseMs (scaledRelease);
        rs.setHoldMs (styleBehavior.holdMs);
        rs.setProgramDependentRelease (styleBehavior.programDepRelease);
    }

    ceiling = ceilingDB;
    ceilingLinear = dbToGainFast (ceilingDB);
    transientLinkAmount = transientLink * 0.01f;
    releaseLinkAmount = releaseLink * 0.01f;
}

void LimiterCore::setSurroundLink (const ChannelConfig::LinkGroups& groups, float transientAll, float releaseAll, bool linkLFE)
{
    linkGroups = groups;
    transientAllAmount = transientAll * 0.01f;
    releaseAllAmount = releaseAll * 0.01f;
    lfeLinked = linkLFE || ! groups.hasLFE;
    groupedLink = transientAllAmount < 1.0f || releaseAllAmount < 1.0f || ! lfeLinked;
}

void LimiterCore::linkInGroups (Reductions& reduction, int numChannels, float amount, float allAmount) const
{
    Reductions deepest {};
    float deepestOfAll = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& d = deepest[(size_t) linkGroups.group[(size_t) ch]];
        d = std::min (d, reduction[(size_t) ch]);
        if (lfeLinked || ! linkGroups.isLFE[(size_t) ch])
            deepestOfAll = std::min (deepestOfAll, reduction[(size_t) ch]);
    }
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& r = reduction[(size_t) ch];
        const float group = deepest[(size_t) linkGroups.group[(size_t) ch]];
        const float all = lfeLinked || ! linkGroups.isLFE[(size_t) ch] ? deepestOfAll : group;
        const float linked = allAmount * all + (1.0f - allAmount) * group;
        r = amount * linked + (1.0f - amount) * r;
    }
}

void LimiterCore::setCeiling (float ceilingDB)
{
    ceiling = ceilingDB;
    ceilingLinear = dbToGainFast (ceilingDB);
}

void LimiterCore::process (float** channelData, int numChannels, int numSamples,
                            float& grOutL, float& grOutR, const float* const* detectData)
{
    const int chCount = std::clamp (numChannels, 1, kMaxChannels);
    std::array<float, kMaxChannels> peakGR {};

    const bool grouped = groupedLink && chCount > 2;
    const bool clip = styleBehavior.clipAmount > 0.0f;
    const float knee = 1.0f - styleBehavior.clipAmount;

    std::array<float, kMaxChannels> transientGR {}, releaseGR {};

    for (int i = 0; i < numSamples; ++i)
    {
        // Channel link for transient GR (min = most reduction, across all channels)
        float linkedTransientGR = 0.0f;
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float x = channelData[ch][i];
            const float d = detectData != nullptr ? detectData[ch][i] : x;
            transientGR[(size_t) ch] = transientStages[(size_t) ch].processSample (x, d, ceilingLinear, ceiling);
            linkedTransientGR = std::min (linkedTransientGR, transientGR[(size_t) ch]);
        }

        if (grouped)
            linkInGroups (transientGR, chCount, transientLinkAmount, transientAllAmount);

        float linkedReleaseGR = 0.0f;
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float tgr = grouped ? transientGR[(size_t) ch]
                                      : transientLinkAmount * linkedTransientGR
                                            + (1.0f - transientLinkAmount) * transientGR[(size_t) ch];
            releaseGR[(size_t) ch] = releaseStages[(size_t) ch].processSample (tgr);
            linkedReleaseGR = std::min (linkedReleaseGR, releaseGR[(size_t) ch]);
        }

        if (grouped)
            linkInGroups (releaseGR, chCount, releaseLinkAmount, releaseAllAmount);

        for (int ch = 0; ch < chCount; ++ch)
        {
            const float finalGR = grouped ? releaseGR[(size_t) ch]
                                          : releaseLinkAmount * linkedReleaseGR
                                                + (1.0f - releaseLinkAmount) * releaseGR[(size_t) ch];

            float output = transientStages[(size_t) ch].readDelayed();
            if (finalGR < 0.0f)
                output *= dbToGainFast (finalGR);

            // Style soft clip, relative to the ceiling, only above the knee
            if (clip)
            {
                const float clipped = ceilingLinear * kneeClip (output / ceilingLinear, knee);
                output = bandLimitClip ? output + clipFilters[(size_t) ch].process (clipped - output)
                                       : clipped;
            }

            channelData[ch][i] = output;
            peakGR[(size_t) ch] = std::min (peakGR[(size_t) ch], finalGR);
        }
    }

    if (chCount <= 2)
    {
        grOutL = peakGR[0];
        grOutR = peakGR[chCount > 1 ? 1 : 0];
    }
    else
    {
        grOutL = grOutR = *std::min_element (peakGR.begin(), peakGR.begin() + chCount);
    }
}
