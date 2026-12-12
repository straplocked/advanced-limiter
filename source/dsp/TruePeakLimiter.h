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

#include <array>
#include <cstdint>
#include <vector>
#include "ChannelConfig.h"

/**
 * Final brickwall stage, running at the base sample rate after downsampling
 * (and after Mid/Side decoding), so the ceiling is enforced on the signal that
 * actually leaves the plugin.
 *
 * Detection:
 *  - True-peak mode: 8x polyphase Kaiser-windowed-sinc interpolation (64 taps
 *    per phase, flat to 0.47 fs within 0.01 dB) with parabolic refinement of
 *    the interpolated maximum.
 *  - Sample-peak mode: |x|.
 *
 * Gain computer (linked across all channels): sliding-window minimum ("hold") over
 * attack + guard samples, one-pole release, then a moving average over the
 * attack length. The signal is delayed so every sample (and its +-guard/2
 * neighbours, which dominate the interpolated inter-sample value) is multiplied
 * by a gain that is already at or below what it requires.
 *
 * Latency is constant and identical in both modes, so toggling True Peak never
 * changes the plugin latency. No allocation after prepare().
 */
class TruePeakLimiter
{
public:
    static constexpr int kOversample = 8;
    static constexpr int kHalfTaps = 32;     // detector look-ahead (base samples)
    static constexpr int kGuard = 8;         // flat-gain guard region (even)

    TruePeakLimiter() = default;

    void prepare (double sampleRate);
    void reset();
    void setCeiling (float ceilingDB);
    void setTruePeakMode (bool shouldDetectTruePeaks) { truePeakMode = shouldDetectTruePeaks; }
    void setReleaseMs (float ms);

    /** In-place, up to ChannelConfig::kMaxChannels channels, all linked. */
    void process (float* const* channels, int numChannels, int numSamples);

    int getLatencySamples() const { return kHalfTaps + attack - 1 + kGuard / 2; }

    /** Deepest gain reduction (dB, <= 0) applied in the last process() call. */
    float getLastGainReductionDb() const { return lastGrDb; }

private:
    float detectPeak (int channel, int64_t r);

    double sr = 48000.0;
    int attack = 24;                 // moving-average length (samples)
    int hold = 32;                   // attack + guard
    int ringSize = 256;              // power of two >= latency + taps
    int ringMask = 255;
    bool truePeakMode = true;
    float ceilingLin = 1.0f;
    float threshold = 1.0f;
    float releaseCoeff = 0.99f;
    float lastGrDb = 0.0f;

    std::array<std::vector<float>, ChannelConfig::kMaxChannels> input;     // raw input history (mirrored ring: 2 x ringSize)
    std::array<float, ChannelConfig::kMaxChannels> prevPhase7 {};
    std::vector<float> intervalReq;              // per-interval requirement (ring)
    std::vector<float> holdVal;                  // monotone deque (ring)
    std::vector<int64_t> holdPos;
    int dqHead = 0, dqCount = 0;
    std::vector<float> avgRing;                  // release output history for the moving average
    double avgSum = 0.0;
    float releasedGain = 1.0f;
    int64_t counter = 0;

    // Interpolation table: phases 1..7, taps m = -(kHalfTaps-1) .. kHalfTaps
    std::array<std::array<float, 2 * kHalfTaps>, kOversample> table {};
};
