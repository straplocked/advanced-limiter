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
#include "ScrollingLevelHistory.h"
#include "../dsp/ChannelConfig.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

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

    float momentaryMax = -100.0f;       // since the last reset
    float shortTermMax = -100.0f;

    // Meters with a fall time, so that no peak between two frames gets lost
    float inputMeterL = Constants::kMeterMinDB;
    float inputMeterR = Constants::kMeterMinDB;
    float grMeter = 0.0f;

    // Per output channel
    using PerChannel = std::array<float, ChannelConfig::kMaxChannels>;
    int numChannels = 2;
    std::array<int, ChannelConfig::kMaxChannels> channelType {};    // juce::AudioChannelSet::ChannelType
    PerChannel outputMeter = filled (Constants::kMeterMinDB);
    PerChannel outputRms = filled (Constants::kMeterMinDB);         // 300 ms; a full-scale sine reads 0 dB
    PerChannel outputTruePeak = filled (-100.0f);                   // highest since the last reset
    PerChannel outputPeak = filled (-100.0f);

    static PerChannel filled (float value)
    {
        PerChannel a;
        a.fill (value);
        return a;
    }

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
    /** The deepest of both channels in the last block, in dB (<= 0). Any thread. */
    float getReduction() const { return reduction.load (std::memory_order_relaxed); }
    void pushTruePeakSample (float sample, int channel);
    void pushClipSample (float sample, float ceilingLinear);
    /** Thread-safe (callable from the UI): the reset happens on the next audio block. */
    void resetLoudness();
    /** Thread-safe (callable from the UI): the reset happens on the next audio block. */
    void resetStatistics();
    /** Only the highest peaks. Thread-safe, like the others. */
    void resetPeaks() { peakResetRequested.store (true); }

    /** Holds the loudness measurement: nothing is added until it goes on. */
    void setLoudnessPaused (bool shouldPause) { loudnessPaused.store (shouldPause); }
    bool isLoudnessPaused() const             { return loudnessPaused.load(); }

    /** Counts loudness resets, so that the display can start over with them. */
    int getLoudnessResetCount() const { return loudnessResetCount.load(); }

    /** Audio thread, after every block: writes the display history. */
    void advanceHistory (int numSamples);

    /** UI thread: calls `consume (point)` for everything new in the history. */
    template <typename Consumer>
    void readHistory (Consumer&& consume)
    {
        const auto scope = historyFifo.read (historyFifo.getNumReady());
        scope.forEach ([&] (int index) { consume (historyPoints[(size_t) index]); });
    }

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
    float fallPerBlock (float dbPerSecond, int numSamples) const { return dbPerSecond * (float) numSamples / (float) currentSampleRate; }

    pfs::TripleBuffer<LimiterMeterFrame> meterBuffer;
    LimiterMeterFrame currentFrame;

    LoudnessMeter loudnessMeter;
    TruePeakMeter truePeakMeter;

    // Resets requested from the UI thread are performed on the audio thread
    std::atomic<bool> loudnessResetRequested { false };
    std::atomic<bool> statisticsResetRequested { false };
    std::atomic<bool> peakResetRequested { false };
    std::atomic<bool> loudnessPaused { false };
    std::atomic<int> loudnessResetCount { 0 };
    void handlePendingResets();

    double currentSampleRate = 44100.0;

    // GR statistics accumulators
    float accumulatedPeakGR = 0.0f;
    float accumulatedAvgGR = 0.0f;
    int accumulatedClipCount = 0;

    int numMeterChannels = 2;
    std::array<int, ChannelConfig::kMaxChannels> channelTypes {};
    std::array<float, ChannelConfig::kMaxChannels> meanSquare {};

    // Display history: one point per 10 ms, handed over without locks. When
    // nobody reads it, new points are dropped.
    juce::AbstractFifo historyFifo { 2048 };
    std::vector<ScrollingHistoryPoint> historyPoints = std::vector<ScrollingHistoryPoint> (2048);
    ScrollingHistoryPoint pendingPoint;
    double historyPhase = 0.0;

    std::atomic<float> reduction { 0.0f };
};
