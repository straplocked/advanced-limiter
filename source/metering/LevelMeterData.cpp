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

#include "LevelMeterData.h"
#include <cmath>
#include <algorithm>

namespace
{
    constexpr float kMeterFall = 26.0f;         // dB per second
    constexpr float kReductionFall = 40.0f;
}

void LevelMeterData::prepare (double sampleRate, const juce::AudioChannelSet& layout)
{
    surroundTruePeak = layout.size() > 2;
    currentSampleRate = sampleRate;

    meterBuffer.resize (1);

    numMeterChannels = std::clamp (layout.size(), 1, ChannelConfig::kMaxChannels);
    channelTypes.fill (0);
    for (int ch = 0; ch < numMeterChannels; ++ch)
        channelTypes[(size_t) ch] = (int) layout.getTypeOfChannel (ch);

    loudnessMeter.prepare (sampleRate);
    loudnessMeter.setChannelWeights (ChannelConfig::loudnessWeights (layout));
    truePeakMeter.prepare (sampleRate);

    reset();
}

void LevelMeterData::reset()
{
    currentFrame = LimiterMeterFrame {};
    currentFrame.numChannels = numMeterChannels;
    currentFrame.channelType = channelTypes;
    meanSquare.fill (0.0f);
    pendingPoint = {};
    historyPhase = 0.0;
    accumulatedPeakGR = 0.0f;
    accumulatedAvgGR = 0.0f;
    accumulatedClipCount = 0;

    loudnessMeter.reset();
    truePeakMeter.reset();
    loudnessResetRequested.store (false);
    statisticsResetRequested.store (false);
}

void LevelMeterData::handlePendingResets()
{
    if (loudnessResetRequested.exchange (false))
    {
        loudnessMeter.reset();
        truePeakMeter.resetPeakHold();
        currentFrame.outputPeak.fill (-100.0f);
        ++loudnessResetCount;
    }

    if (peakResetRequested.exchange (false))
    {
        truePeakMeter.resetPeakHold();
        currentFrame.outputPeak.fill (-100.0f);
    }

    if (statisticsResetRequested.exchange (false))
    {
        accumulatedPeakGR = 0.0f;
        accumulatedAvgGR = 0.0f;
        accumulatedClipCount = 0;
    }
}

void LevelMeterData::pushInputLevel (const juce::AudioBuffer<float>& buffer)
{
    handlePendingResets();

    peaksOf (buffer, currentFrame.inputL, currentFrame.inputR);

    const float fall = fallPerBlock (kMeterFall, buffer.getNumSamples());
    currentFrame.inputMeterL = std::max (currentFrame.inputL, currentFrame.inputMeterL - fall);
    currentFrame.inputMeterR = std::max (currentFrame.inputR, currentFrame.inputMeterR - fall);
    pendingPoint.inputLevel = std::max ({ pendingPoint.inputLevel, currentFrame.inputL, currentFrame.inputR });
}

void LevelMeterData::peaksOf (const juce::AudioBuffer<float>& buffer, float& left, float& right) const
{
    // Mono / stereo: per channel. Surround: the loudest channel on both bars.
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0)
        return;
    if (numChannels <= 2)
    {
        left = computePeakDB (buffer.getReadPointer (0), numSamples);
        right = numChannels > 1 ? computePeakDB (buffer.getReadPointer (1), numSamples) : left;
        return;
    }
    float loudest = Constants::kMeterMinDB;
    for (int ch = 0; ch < numChannels; ++ch)
        loudest = std::max (loudest, computePeakDB (buffer.getReadPointer (ch), numSamples));
    left = right = loudest;
}

void LevelMeterData::pushOutputLevel (const juce::AudioBuffer<float>& buffer)
{
    handlePendingResets();

    int numSamples = buffer.getNumSamples();
    int numChannels = buffer.getNumChannels();

    peaksOf (buffer, currentFrame.outputL, currentFrame.outputR);

    // Feed loudness meter with output audio
    const float* const* channelData = buffer.getArrayOfReadPointers();
    if (! loudnessPaused.load())
        loudnessMeter.pushBlock (channelData, numChannels, numSamples);

    const float fall = fallPerBlock (kMeterFall, numSamples);
    const float rmsCoeff = 1.0f - std::exp (-1.0f / (0.3f * (float) currentSampleRate));
    for (int ch = 0; ch < std::min (numChannels, numMeterChannels); ++ch)
    {
        const auto c = (size_t) ch;
        const float peak = computePeakDB (channelData[ch], numSamples);
        currentFrame.outputMeter[c] = std::max (peak, currentFrame.outputMeter[c] - fall);
        currentFrame.outputPeak[c] = std::max (peak, currentFrame.outputPeak[c]);
        currentFrame.outputTruePeak[c] = truePeakMeter.getTruePeakDB (ch);

        float ms = meanSquare[c];
        for (int i = 0; i < numSamples; ++i)
            ms += rmsCoeff * (channelData[ch][i] * channelData[ch][i] - ms);
        meanSquare[c] = ms;
        // 2: a full-scale sine reads 0 dB (AES-17)
        currentFrame.outputRms[c] = std::max (Constants::kMeterMinDB, 10.0f * std::log10 (2.0f * ms + 1.0e-12f));
    }

    // Get LUFS values
    currentFrame.momentaryLUFS = (float) loudnessMeter.getMomentaryLUFS();
    currentFrame.shortTermLUFS = (float) loudnessMeter.getShortTermLUFS();
    currentFrame.integratedLUFS = (float) loudnessMeter.getIntegratedLUFS();

    currentFrame.lra = loudnessMeter.getLRA();
    currentFrame.momentaryMax = (float) loudnessMeter.getMaxMomentaryLUFS();
    currentFrame.shortTermMax = (float) loudnessMeter.getMaxShortTermLUFS();

    // Publish the completed frame
    publishFrame();
}

void LevelMeterData::advanceHistory (int numSamples)
{
    pendingPoint.outputLevel = std::max ({ pendingPoint.outputLevel, currentFrame.outputL, currentFrame.outputR });
    pendingPoint.gainReduction = std::min ({ pendingPoint.gainReduction, currentFrame.grL, currentFrame.grR });
    pendingPoint.momentary = currentFrame.momentaryLUFS;
    pendingPoint.shortTerm = currentFrame.shortTermLUFS;
    pendingPoint.integrated = currentFrame.integratedLUFS;
    currentFrame.grMeter = std::min ({ currentFrame.grL, currentFrame.grR, currentFrame.grMeter + fallPerBlock (kReductionFall, numSamples) });

    // A host block longer than a point fills several points alike
    historyPhase += (double) numSamples * ScrollingLevelHistory::kPointsPerSecond / currentSampleRate;
    if (historyPhase < 1.0)
        return;
    while (historyPhase >= 1.0)
    {
        historyPhase -= 1.0;
        const auto scope = historyFifo.write (1);
        if (scope.blockSize1 > 0)
            historyPoints[(size_t) scope.startIndex1] = pendingPoint;
        else if (scope.blockSize2 > 0)
            historyPoints[(size_t) scope.startIndex2] = pendingPoint;
    }
    pendingPoint = {};
}

void LevelMeterData::pushGainReduction (float grL, float grR)
{
    reduction.store (juce::jmin (0.0f, grL, grR), std::memory_order_relaxed);
    currentFrame.grL = grL;
    currentFrame.grR = grR;

    // Track peak GR (most negative = deepest reduction)
    float blockGR = std::min (grL, grR);
    accumulatedPeakGR = std::min (accumulatedPeakGR, blockGR);

    // EMA of block GR (alpha ~0.01 gives ~3 second averaging at 30fps block rate)
    constexpr float kGRAvgAlpha = 0.01f;
    accumulatedAvgGR = accumulatedAvgGR + kGRAvgAlpha * (blockGR - accumulatedAvgGR);

    // Write accumulated stats into the frame
    currentFrame.peakGR = accumulatedPeakGR;
    currentFrame.avgGR = accumulatedAvgGR;
}

void LevelMeterData::pushTruePeakSample (float sample, int channel)
{
    truePeakMeter.processSample (sample, channel);

    if (channel <= 1)
    {
        currentFrame.truePeakL = truePeakMeter.getTruePeakDB (0);
        currentFrame.truePeakR = truePeakMeter.getTruePeakDB (1);
    }
    if (surroundTruePeak)
    {
        // Surround: the highest true peak of all channels on both bars
        currentFrame.truePeakL = currentFrame.truePeakR = truePeakMeter.getMaxTruePeakDB();
    }
}

void LevelMeterData::resetLoudness()
{
    loudnessResetRequested.store (true);
}

void LevelMeterData::pushClipSample (float sample, float ceilingLinear)
{
    if (std::fabs (sample) >= ceilingLinear - 1e-7f)
        accumulatedClipCount++;

    currentFrame.clipCount = accumulatedClipCount;
}

void LevelMeterData::resetStatistics()
{
    statisticsResetRequested.store (true);
}

void LevelMeterData::publishFrame()
{
    LimiterMeterFrame* dest = meterBuffer.getWritePointer();
    *dest = currentFrame;
    meterBuffer.finishWrite();
}

float LevelMeterData::computePeakDB (const float* data, int numSamples) const
{
    float maxAbs = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float absVal = std::fabs (data[i]);
        if (absVal > maxAbs)
            maxAbs = absVal;
    }

    if (maxAbs < 1e-10f)
        return Constants::kMeterMinDB;

    float db = 20.0f * std::log10 (maxAbs);
    return std::max (db, Constants::kMeterMinDB);
}
