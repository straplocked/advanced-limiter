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
#include <pfs_core/pfs_core.h>
#include "../utils/Constants.h"
#include "LoudnessMeter.h"
#include "LoudnessRangeMeter.h"
#include "TruePeakMeter.h"
#include <array>
#include <atomic>

/**
 * @file LevelMeterData.h
 * @brief Limiter-specific meter frame and triple-buffer publishing for lock-free
 *        audio-thread to UI-thread metering data transfer.
 */

struct LimiterMeterFrame
{
    float inputL = Constants::kMeterMinDB;
    float inputR = Constants::kMeterMinDB;
    float outputL = Constants::kMeterMinDB;
    float outputR = Constants::kMeterMinDB;
    float grL = 0.0f;
    float grR = 0.0f;
    float truePeakL = Constants::kMeterMinDB;
    float truePeakR = Constants::kMeterMinDB;
    float momentaryLUFS = -100.0f;
    float shortTermLUFS = -100.0f;
    float integratedLUFS = -100.0f;
    float lra = 0.0f;

    // GR statistics
    float peakGR = 0.0f;       // Most extreme GR seen (dB, <= 0)
    float avgGR = 0.0f;        // Exponential moving average of GR (dB)
    int clipCount = 0;          // Number of output samples exceeding ceiling
};

class LevelMeterData
{
public:
    LevelMeterData() = default;

    /** layout: sets the BS.1770 loudness channel weights, and surround
        metering (loudest channel on both bars) for more than two channels. */
    void prepare (double sampleRate, const juce::AudioChannelSet& layout = juce::AudioChannelSet::stereo());
    void reset();

    void pushInputLevel (const juce::AudioBuffer<float>& buffer);
    void pushOutputLevel (const juce::AudioBuffer<float>& buffer);
    void pushGainReduction (float grL, float grR);
    void pushTruePeakSample (float sample, int channel);
    void pushClipSample (float sample, float ceilingLinear);
    /** Thread-safe (callable from the UI): the reset happens on the next audio block. */
    void resetLoudness();
    /** Thread-safe (callable from the UI): the reset happens on the next audio block. */
    void resetStatistics();

    pfs::TripleBuffer<LimiterMeterFrame>& getBuffer() { return meterBuffer; }

    // Cached latest frame for multi-consumer access (avoids TripleBuffer contention)
    const LimiterMeterFrame& getLatestFrame() const { return latestFrame; }
    bool swapAndCache()
    {
        if (meterBuffer.swapRead())
        {
            latestFrame = *meterBuffer.getReadPointer();
            return true;
        }
        return false;
    }

private:
    LimiterMeterFrame latestFrame;
    void publishFrame();
    float computePeakDB (const float* data, int numSamples) const;
    void peaksOf (const juce::AudioBuffer<float>& buffer, float& left, float& right) const;
    bool surroundTruePeak = false;

    pfs::TripleBuffer<LimiterMeterFrame> meterBuffer;
    LimiterMeterFrame currentFrame;

    LoudnessMeter loudnessMeter;
    TruePeakMeter truePeakMeter;

    // Resets requested from the UI thread are performed on the audio thread
    std::atomic<bool> loudnessResetRequested { false };
    std::atomic<bool> statisticsResetRequested { false };
    void handlePendingResets();

    double currentSampleRate = 44100.0;

    // GR statistics accumulators
    float accumulatedPeakGR = 0.0f;
    float accumulatedAvgGR = 0.0f;
    int accumulatedClipCount = 0;
};
