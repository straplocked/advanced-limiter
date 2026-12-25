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

#include "LimiterEngine.h"
#include "../utils/MathUtils.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace
{
    /** NaN/Inf -> 0. Bit test, because -ffast-math lets the compiler assume
        std::isfinite() is always true. One bad host sample would otherwise
        poison the delay lines and running sums until the plugin is reset. */
    inline float sanitise (float x) noexcept
    {
        uint32_t bits;
        std::memcpy (&bits, &x, sizeof (bits));
        return (bits & 0x7f800000u) == 0x7f800000u ? 0.0f : x;
    }

    constexpr float kMaxLookaheadMs = 5.0f;          // Lookahead parameter maximum
    constexpr double kCeilingSlewDbPerSec = 40.0;    // output-level moves are ramped
    constexpr int kRampChunk = 32;                   // sub-block size while ramping
}

LimiterEngine::LimiterEngine()
{
}

int LimiterEngine::desiredLookaheadSamplesBase() const
{
    const float ms = std::clamp (cachedParams.lookaheadMs, 0.0f, kMaxLookaheadMs);
    return std::max (1, (int) std::lround (ms * 0.001 * currentSampleRate));
}

void LimiterEngine::prepare (double sampleRate, int maxBlockSize, int numChannels)
{
    prepare (sampleRate, maxBlockSize, ChannelConfig::defaultLayout (numChannels));
}

void LimiterEngine::prepare (double sampleRate, int maxBlockSize, const juce::AudioChannelSet& layout)
{
    currentSampleRate = sampleRate;
    currentBlockSize = std::max (1, maxBlockSize);
    preparedChannels = std::clamp (layout.size(), 1, ChannelConfig::kMaxChannels);

    const auto namedLayout = layout.size() == preparedChannels ? layout : ChannelConfig::defaultLayout (preparedChannels);
    linkGroups = { ChannelConfig::linkGroups (namedLayout, false), ChannelConfig::linkGroups (namedLayout, true) };

    // Chunks never exceed currentBlockSize (process() splits larger host blocks)
    oversampler.prepare (sampleRate, currentBlockSize, preparedChannels);
    appliedOversample = std::clamp (cachedParams.oversample, 0, Oversampler::kMaxFactorIndex);
    appliedLookaheadBase = desiredLookaheadSamplesBase();
    oversampler.setFactor (appliedOversample);
    scOversampler.prepare (sampleRate, currentBlockSize, preparedChannels);
    scOversampler.setFactor (appliedOversample);
    scWork.setSize (preparedChannels, currentBlockSize);

    const int maxFactor = 1 << Oversampler::kMaxFactorIndex;
    const int maxLookaheadBase = (int) std::ceil (kMaxLookaheadMs * 0.001 * sampleRate) + 1;
    limiterCore.prepare (oversampler.getUpsampledRate(), maxLookaheadBase * maxFactor);
    limiterCore.setSampleRate (oversampler.getUpsampledRate());

    dcFilter.prepare (sampleRate);
    truePeakLimiter.prepare (sampleRate);
    dithering.prepare (sampleRate);

    // Dry delay: large enough for the worst-case latency plus one block
    const int maxLatency = maxLookaheadBase + oversampler.getMaxLatencySamples()
                         + truePeakLimiter.getLatencySamples() + currentBlockSize + 8;
    int size = 1;
    while (size < maxLatency)
        size <<= 1;
    dryMask = size - 1;
    for (int ch = 0; ch < ChannelConfig::kMaxChannels; ++ch)
    {
        const size_t len = ch < preparedChannels ? (size_t) size : 0;
        dryPre[(size_t) ch].assign (len, 0.0f);
        dryPost[(size_t) ch].assign (len, 0.0f);
    }

    meterData.prepare (sampleRate, namedLayout);

    gainSmoothCoeff = (float) std::exp (-1.0 / (0.02 * sampleRate));
    mixStep = (float) (1.0 / (0.01 * sampleRate));
    fadeStep = (float) (1.0 / (0.005 * sampleRate));
    fadeState = Fade::none;
    fadeGain = 1.0f;
    fadeHoldSamples = 0;

    prepared = true;
    reset();
    updateParameters (cachedParams);
}

void LimiterEngine::reset()
{
    limiterCore.reset();
    dcFilter.reset();
    oversampler.reset();
    scOversampler.reset();
    truePeakLimiter.reset();
    dithering.reset();
    meterData.reset();

    for (int ch = 0; ch < ChannelConfig::kMaxChannels; ++ch)
    {
        std::fill (dryPre[(size_t) ch].begin(), dryPre[(size_t) ch].end(), 0.0f);
        std::fill (dryPost[(size_t) ch].begin(), dryPost[(size_t) ch].end(), 0.0f);
    }
    dryWrite = 0;

    // Jump straight to the current targets (no fade-in after a reset)
    smoothedInputGain = MathUtils::dbToGain (cachedParams.inputGain);
    smoothedCeilingDb = cachedParams.outputLevel;
    smoothedUnityGain = cachedParams.unityGain ? MathUtils::dbToGain (-cachedParams.inputGain) : 1.0f;
    bypassMix = cachedParams.bypass ? 1.0f : 0.0f;
    deltaMix = cachedParams.delta ? 1.0f : 0.0f;
    encodeMS = decodeMS = cachedParams.channelMode;
    msSwitchCountdown = 0;
}

void LimiterEngine::updateParameters (const LimiterParameters& params)
{
    cachedParams = params;
    cachedParams.oversample = std::clamp (params.oversample, 0, Oversampler::kMaxFactorIndex);

    if (! prepared)
    {
        appliedLookaheadBase = desiredLookaheadSamplesBase();
        appliedOversample = cachedParams.oversample;
    }

    limiterCore.setBandLimitClip (oversampler.getFactor() == 1);
    limiterCore.updateParameters (
        appliedLookaheadBase * oversampler.getFactor(),
        params.attackMs,
        params.releaseMs,
        params.transientLink,
        params.releaseLink,
        smoothedCeilingDb,
        static_cast<LimiterStyle> (std::clamp (params.limiterStyle, 0, 7)));

    limiterCore.setSurroundLink (linkGroups[params.linkCentre ? 1 : 0], params.transientLinkAll, params.releaseLinkAll, params.linkLFE);

    truePeakLimiter.setCeiling (smoothedCeilingDb);
    truePeakLimiter.setTruePeakMode (params.truePeak);
    truePeakLimiter.setReleaseMs (10.0f);

    dithering.setEnabled (params.ditherOn);
    dithering.setBitDepth (params.ditherBits);
    dithering.setNoiseShaping (params.noiseShape);
}

void LimiterEngine::applyLatencySettings()
{
    appliedLookaheadBase = desiredLookaheadSamplesBase();

    const bool rateChanged = appliedOversample != cachedParams.oversample;
    if (rateChanged)
    {
        appliedOversample = cachedParams.oversample;
        oversampler.setFactor (appliedOversample);
        scOversampler.setFactor (appliedOversample);
        limiterCore.setSampleRate (oversampler.getUpsampledRate());   // clears the delay lines
    }

    updateParameters (cachedParams);   // re-derive delay and rate-dependent coefficients

    // After a rate switch the pipeline restarts empty: stay muted until real
    // audio reaches the output, then fade in. After a lookahead change the jump
    // in delay still has to travel through the stages behind the limiter core.
    fadeHoldSamples = rateChanged ? getLatencySamples() : getLatencySamples() - appliedLookaheadBase;
}

int LimiterEngine::getLatencySamples() const
{
    return appliedLookaheadBase + oversampler.getLatencySamples() + truePeakLimiter.getLatencySamples();
}

void LimiterEngine::process (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain)
{
    if (! prepared)
        return;

    const int total = buffer.getNumSamples();
    const int numCh = std::min (buffer.getNumChannels(), preparedChannels);
    if (numCh <= 0 || total <= 0)
        return;

    // Hosts may send more samples than announced in prepareToPlay; split.
    // While the ceiling is ramping, use short sub-blocks so the ramp is smooth.
    for (int start = 0; start < total;)
    {
        const bool ramping = std::abs (cachedParams.outputLevel - smoothedCeilingDb) > 1e-4f;
        const int n = std::min (ramping ? std::min (kRampChunk, currentBlockSize) : currentBlockSize, total - start);
        juce::AudioBuffer<float> chunk (buffer.getArrayOfWritePointers(), numCh, start, n);
        processChunk (chunk, sidechain, start);
        start += n;
    }
}

void LimiterEngine::processChunk (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain, int scStart)
{
    juce::ScopedNoDenormals noDenormals;

    if (fadeState == Fade::none
        && (desiredLookaheadSamplesBase() != appliedLookaheadBase || cachedParams.oversample != appliedOversample))
        fadeState = Fade::out;

    const int numChannels = std::min (buffer.getNumChannels(), preparedChannels);
    const int numSamples = buffer.getNumSamples();

    // Ramp the ceiling (avoids a gain step when Output Level is moved)
    {
        const float maxStep = (float) (kCeilingSlewDbPerSec * numSamples / currentSampleRate);
        smoothedCeilingDb += std::clamp (cachedParams.outputLevel - smoothedCeilingDb, -maxStep, maxStep);
        limiterCore.setCeiling (smoothedCeilingDb);
        truePeakLimiter.setCeiling (smoothedCeilingDb);
    }
    float* const* data = buffer.getArrayOfWritePointers();

    // 1. Dry copy (pre gain), input gain (smoothed), dry copy (post gain)
    const float targetGain = MathUtils::dbToGain (cachedParams.inputGain);
    for (int i = 0; i < numSamples; ++i)
    {
        smoothedInputGain = targetGain + (smoothedInputGain - targetGain) * gainSmoothCoeff;
        const size_t w = (size_t) ((dryWrite + i) & dryMask);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = sanitise (data[ch][i]);
            dryPre[(size_t) ch][w] = x;
            data[ch][i] = x * smoothedInputGain;
            dryPost[(size_t) ch][w] = data[ch][i];
        }
    }

    meterData.pushInputLevel (buffer);

    // 2. Mid/Side encode. Decoding switches only after the samples encoded
    //    the old way have left the core, so toggling never mis-decodes.
    const int msDelay = limiterCore.getLatencySamples() / oversampler.getFactor() + oversampler.getLatencySamples();
    if (cachedParams.channelMode != encodeMS)
    {
        encodeMS = cachedParams.channelMode;
        msSwitchCountdown = msDelay;
        if (msSwitchCountdown == 0)
            decodeMS = encodeMS;
    }

    constexpr float kScale = 0.7071067811865476f;
    if (encodeMS && numChannels == 2)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = data[0][i], r = data[1][i];
            data[0][i] = (l + r) * kScale;
            data[1][i] = (l - r) * kScale;
        }
    }

    // 3. DC filter
    if (cachedParams.dcFilter)
        dcFilter.process (const_cast<float**> (data), numChannels, numSamples);

    // 3b. External sidechain key: same input gain, M/S matrix and oversampling
    //     as the audio so the detector sees a comparable signal
    const float* const* detect = nullptr;
    const bool useSidechain = cachedParams.scExternal && sidechain != nullptr
                              && sidechain->getNumChannels() > 0
                              && sidechain->getNumSamples() >= scStart + numSamples;
    if (useSidechain)
    {
        scWork.setSize (numChannels, numSamples, false, false, true);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            // Stereo key: L/R on L/R; for surround the key channels repeat
            const float* src = sidechain->getReadPointer (ch % sidechain->getNumChannels(), scStart);
            float* dst = scWork.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                dst[i] = sanitise (src[i]) * smoothedInputGain;
        }
        if (encodeMS && numChannels == 2)
        {
            float* l = scWork.getWritePointer (0);
            float* r = scWork.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                const float a = l[i], b = r[i];
                l[i] = (a + b) * kScale;
                r[i] = (a - b) * kScale;
            }
        }
    }

    // 4. Oversampled lookahead limiter
    float* scData[ChannelConfig::kMaxChannels] = {};
    if (useSidechain)
    {
        auto scBlock = scOversampler.upsample (scWork);
        const int scChannels = std::min ((int) scBlock.getNumChannels(), numChannels);
        for (int ch = 0; ch < numChannels; ++ch)
            scData[ch] = scBlock.getChannelPointer ((size_t) std::min (ch, scChannels - 1));
        detect = scData;
    }

    auto oversampledBlock = oversampler.upsample (buffer);
    const int osSamples = (int) oversampledBlock.getNumSamples();
    const int osChannels = std::min ((int) oversampledBlock.getNumChannels(), numChannels);
    float* osData[ChannelConfig::kMaxChannels] = {};
    for (int ch = 0; ch < osChannels; ++ch)
        osData[ch] = oversampledBlock.getChannelPointer ((size_t) ch);

    float grL = 0.0f, grR = 0.0f;
    limiterCore.process (osData, osChannels, osSamples, grL, grR, detect);
    oversampler.downsample (buffer);

    // 5. Mid/Side decode (sample-accurate switch)
    if (numChannels == 2 && (decodeMS || msSwitchCountdown > 0))
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (decodeMS)
            {
                const float m = data[0][i], s = data[1][i];
                data[0][i] = (m + s) * kScale;
                data[1][i] = (m - s) * kScale;
            }
            // After decoding: msSwitchCountdown samples are still in the old format
            if (msSwitchCountdown > 0 && --msSwitchCountdown == 0)
                decodeMS = encodeMS;
        }
    }

    // 6. Final brickwall stage on the L/R signal that leaves the plugin
    truePeakLimiter.process (data, numChannels, numSamples);
    const float finalGr = truePeakLimiter.getLastGainReductionDb();
    grL = std::min (grL, finalGr);
    grR = std::min (grR, finalGr);

    // 7. Metering of the limited signal
    const float ceilingLinear = MathUtils::dbToGain (smoothedCeilingDb);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* d = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            meterData.pushClipSample (d[i], ceilingLinear);
            meterData.pushTruePeakSample (d[i], ch);
        }
    }
    meterData.pushGainReduction (grL, grR);
    meterData.pushOutputLevel (buffer);
    meterData.advanceHistory (numSamples);

    // 8. Monitoring (delta, unity gain), dither, bypass crossfade
    const int latency = getLatencySamples();
    // Audition (listen to what the limiter removes) is the same signal as Delta
    const float deltaTarget = (cachedParams.delta || cachedParams.audition) ? 1.0f : 0.0f;
    const float bypassTarget = cachedParams.bypass ? 1.0f : 0.0f;
    const float unityTarget = cachedParams.unityGain ? MathUtils::dbToGain (-cachedParams.inputGain) : 1.0f;
    const bool monitoring = deltaTarget > 0.0f || cachedParams.unityGain || deltaMix > 0.0f
                            || std::abs (smoothedUnityGain - 1.0f) > 1e-6f;
    dithering.setOutputLimit (monitoring ? 1.0f : ceilingLinear);

    for (int i = 0; i < numSamples; ++i)
    {
        deltaMix += std::clamp (deltaTarget - deltaMix, -mixStep, mixStep);
        bypassMix += std::clamp (bypassTarget - bypassMix, -mixStep, mixStep);
        smoothedUnityGain = unityTarget + (smoothedUnityGain - unityTarget) * gainSmoothCoeff;

        const size_t r = (size_t) ((dryWrite + i - latency) & dryMask);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float y = data[ch][i];
            if (deltaMix > 0.0f)
                y += deltaMix * ((dryPost[(size_t) ch][r] - y) - y);
            y *= smoothedUnityGain;

            if (cachedParams.ditherOn && bypassMix < 1.0f)
                y = dithering.processSample (y, ch);

            if (bypassMix > 0.0f)
                y += bypassMix * (dryPre[(size_t) ch][r] - y);

            data[ch][i] = y;
        }
    }

    // Latency-change fade (see header)
    if (fadeState != Fade::none)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (fadeState == Fade::out)
                fadeGain = std::max (0.0f, fadeGain - fadeStep);
            else if (fadeHoldSamples > 0)
                --fadeHoldSamples;
            else
                fadeGain = std::min (1.0f, fadeGain + fadeStep);

            for (int ch = 0; ch < numChannels; ++ch)
                data[ch][i] *= fadeGain;
        }

        if (fadeState == Fade::out && fadeGain <= 0.0f)
        {
            applyLatencySettings();
            fadeState = Fade::in;
        }
        else if (fadeState == Fade::in && fadeGain >= 1.0f)
        {
            fadeState = Fade::none;
        }
    }

    dryWrite += numSamples;
}
