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

void LimiterCore::setCeiling (float ceilingDB)
{
    ceiling = ceilingDB;
    ceilingLinear = dbToGainFast (ceilingDB);
}

void LimiterCore::process (float** channelData, int numChannels, int numSamples,
                            float& grOutL, float& grOutR, const float* const* detectData)
{
    const int chCount = std::min (numChannels, 2);
    float peakGRL = 0.0f;
    float peakGRR = 0.0f;

    const bool clip = styleBehavior.clipAmount > 0.0f;
    const float knee = 1.0f - styleBehavior.clipAmount;

    for (int i = 0; i < numSamples; ++i)
    {
        float transientGR[2] = { 0.0f, 0.0f };
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float x = channelData[ch][i];
            const float d = detectData != nullptr ? detectData[ch][i] : x;
            transientGR[ch] = transientStages[(size_t) ch].processSample (x, d, ceilingLinear, ceiling);
        }

        if (chCount == 1)
            transientGR[1] = transientGR[0];

        // Channel link for transient GR (min = most reduction)
        const float linkedTransientGR = std::min (transientGR[0], transientGR[1]);
        float releaseGR[2] = { 0.0f, 0.0f };
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float tgr = transientLinkAmount * linkedTransientGR
                            + (1.0f - transientLinkAmount) * transientGR[ch];
            releaseGR[ch] = releaseStages[(size_t) ch].processSample (tgr);
        }

        if (chCount == 1)
            releaseGR[1] = releaseGR[0];

        const float linkedReleaseGR = std::min (releaseGR[0], releaseGR[1]);
        float finalGR[2] = { 0.0f, 0.0f };
        for (int ch = 0; ch < chCount; ++ch)
        {
            finalGR[ch] = releaseLinkAmount * linkedReleaseGR
                        + (1.0f - releaseLinkAmount) * releaseGR[ch];

            float output = transientStages[(size_t) ch].readDelayed();
            if (finalGR[ch] < 0.0f)
                output *= dbToGainFast (finalGR[ch]);

            // Style soft clip, relative to the ceiling, only above the knee
            if (clip)
                output = ceilingLinear * kneeClip (output / ceilingLinear, knee);

            channelData[ch][i] = output;
        }

        peakGRL = std::min (peakGRL, finalGR[0]);
        peakGRR = std::min (peakGRR, finalGR[chCount > 1 ? 1 : 0]);
    }

    grOutL = peakGRL;
    grOutR = peakGRR;
}
