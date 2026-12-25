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
#include "LimiterCore.h"
#include "DCFilter.h"
#include "Oversampler.h"
#include "TruePeakLimiter.h"
#include "Dithering.h"
#include "ChannelConfig.h"
#include "../parameters/LimiterParameterAttachment.h"
#include "../metering/LevelMeterData.h"
#include <array>
#include <cstdint>
#include <vector>

/**
 * Signal flow (per block, all allocation-free after prepare()):
 *
 *  input gain (smoothed) -> [M/S encode] -> [DC filter] -> oversample up
 *  -> LimiterCore (lookahead, styles) -> oversample down -> [M/S decode]
 *  -> final brickwall stage (true-peak or sample-peak, L/R) -> meters
 *  -> delta / unity-gain monitoring -> dither (last) -> bypass crossfade
 *
 * Latency = lookahead + oversampler + final stage, all in base-rate samples.
 * Bypass and delta use a latency-aligned copy of the input.
 *
 * Channels: mono, stereo and surround up to ChannelConfig::kMaxChannels
 * (9.1.6), all channels linked. Mid/Side only applies to stereo.
 */
class LimiterEngine
{
public:
    LimiterEngine();

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    /** Same, with the host's channel layout (sets the loudness channel weights). */
    void prepare (double sampleRate, int maxBlockSize, const juce::AudioChannelSet& layout);
    void reset();
    void updateParameters (const LimiterParameters& params);
    /** sidechain (optional): external key for detection, used when the
        SC External parameter is on. Same number of samples as `buffer`. */
    void process (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain = nullptr);

    int getNumChannels() const { return preparedChannels; }

    LevelMeterData& getMeterData() { return meterData; }

    /** Latency for the current parameters, in base-rate samples. */
    int getLatencySamples() const;

private:
    void processChunk (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* sidechain, int scStart);
    void applyLatencySettings();
    int desiredLookaheadSamplesBase() const;

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    int preparedChannels = 2;
    bool prepared = false;

    LimiterCore limiterCore;
    DCFilter dcFilter;
    Oversampler oversampler;
    Oversampler scOversampler;                    // external sidechain path
    juce::AudioBuffer<float> scWork;
    TruePeakLimiter truePeakLimiter;
    Dithering dithering;

    // Latency-aligned dry signal: pre input gain (bypass) and post input gain (delta)
    std::array<std::vector<float>, ChannelConfig::kMaxChannels> dryPre, dryPost;
    int dryMask = 0;
    int64_t dryWrite = 0;

    // Smoothed controls
    float smoothedInputGain = 1.0f;
    float smoothedCeilingDb = -0.3f;
    float smoothedUnityGain = 1.0f;
    float bypassMix = 0.0f;
    float deltaMix = 0.0f;
    float gainSmoothCoeff = 0.999f;   // one-pole, ~20 ms
    float mixStep = 0.001f;           // linear ramp, ~10 ms

    // Mid/Side switching: decoding follows encoding after the processing delay
    bool encodeMS = false;
    bool decodeMS = false;
    int msSwitchCountdown = 0;

    // Linking for the current layout, without and with the centre in its pair
    std::array<ChannelConfig::LinkGroups, 2> linkGroups;

    LimiterParameters cachedParams;
    LevelMeterData meterData;

    // Lookahead / oversampling change the latency. They are applied while the
    // output is briefly faded out (5 ms out, 5 ms in) so the jump in delay
    // never produces a click.
    int appliedLookaheadBase = 1;
    int appliedOversample = 0;
    enum class Fade { none, out, in };
    Fade fadeState = Fade::none;
    float fadeGain = 1.0f;
    float fadeStep = 0.004f;
    int fadeHoldSamples = 0;
};
