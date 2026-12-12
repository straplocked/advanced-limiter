/*
 * Advanced Limiter - Open-source lookahead limiter plugin
 * Copyright (C) 2024-2026 Advanced Limiter contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "Oversampler.h"
#include <algorithm>
#include <cmath>

void Oversampler::prepare (double sampleRate, int maxBlockSize, int numChannels)
{
    baseSampleRate = sampleRate;

    for (int idx = 1; idx <= kMaxFactorIndex; ++idx)
    {
        auto os = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) std::max (1, numChannels), (size_t) idx,
            juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple,
            true,    // maximum quality
            true);   // integer latency (exact PDC / dry alignment)
        os->initProcessing ((size_t) std::max (1, maxBlockSize));
        oversamplers[(size_t) idx] = std::move (os);
    }

    const int idx = factorIndex;
    factorIndex = -1;
    setFactor (idx);
    reset();
}

void Oversampler::reset()
{
    for (auto& os : oversamplers)
        if (os != nullptr)
            os->reset();
}

void Oversampler::setFactor (int idx)
{
    idx = std::clamp (idx, 0, kMaxFactorIndex);
    if (idx == factorIndex)
        return;

    factorIndex = idx;
    factor = 1 << idx;
    upsampledRate = baseSampleRate * factor;
    active = idx == 0 ? nullptr : oversamplers[(size_t) idx].get();

    if (active != nullptr)
        active->reset();
}

juce::dsp::AudioBlock<float> Oversampler::upsample (juce::AudioBuffer<float>& buffer)
{
    if (active == nullptr)
        return juce::dsp::AudioBlock<float> (buffer);

    juce::dsp::AudioBlock<float> inputBlock (buffer);
    return active->processSamplesUp (inputBlock);
}

void Oversampler::downsample (juce::AudioBuffer<float>& buffer)
{
    if (active == nullptr)
        return;

    juce::dsp::AudioBlock<float> outputBlock (buffer);
    active->processSamplesDown (outputBlock);
}

int Oversampler::getLatencySamples() const
{
    if (active == nullptr)
        return 0;
    return (int) std::lround (active->getLatencyInSamples());
}

int Oversampler::getMaxLatencySamples() const
{
    int m = 0;
    for (auto& os : oversamplers)
        if (os != nullptr)
            m = std::max (m, (int) std::lround (os->getLatencyInSamples()));
    return m;
}
