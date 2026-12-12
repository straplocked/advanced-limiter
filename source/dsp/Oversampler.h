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

#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <memory>

/**
 * Wrapper around juce::dsp::Oversampling.
 *
 * - Linear-phase (FIR equiripple) half-band stages with integer latency, so the
 *   reported plugin latency is exact and the dry path (delta, bypass) can be
 *   aligned sample-accurately.
 * - One instance per factor is created in prepare(), so switching factors on the
 *   audio thread never allocates.
 * - JUCE supports at most 16x (factor index 4).
 */
class Oversampler
{
public:
    static constexpr int kMaxFactorIndex = 4; // 16x

    Oversampler() = default;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    void setFactor (int factorIndex);  // 0=1x, 1=2x, 2=4x, 3=8x, 4=16x

    juce::dsp::AudioBlock<float> upsample (juce::AudioBuffer<float>& buffer);
    void downsample (juce::AudioBuffer<float>& buffer);

    int getLatencySamples() const;
    int getMaxLatencySamples() const;
    double getUpsampledRate() const { return upsampledRate; }
    int getFactor() const { return factor; }
    int getFactorIndex() const { return factorIndex; }

private:
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, kMaxFactorIndex + 1> oversamplers;
    juce::dsp::Oversampling<float>* active = nullptr;
    int factor = 1;
    int factorIndex = 0;
    double baseSampleRate = 44100.0;
    double upsampledRate = 44100.0;
};
