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

#include "TransientStage.h"
#include <cmath>
#include <algorithm>

void TransientStage::setSampleRate (double sampleRate)
{
    msCoeff = (float) std::exp (-1.0 / (0.020 * std::max (1.0, sampleRate)));
}

void TransientStage::prepare (double sampleRate, int maxDelaySamples)
{
    setSampleRate (sampleRate);
    size = std::max (2, maxDelaySamples + 2);
    delayLine.assign ((size_t) size, 0.0f);
    grLine.assign ((size_t) size, 0.0f);
    dqVal.assign ((size_t) size, 0.0f);
    dqPos.assign ((size_t) size, 0);
    delay = std::min (delay, size - 2);
    window = std::clamp (window, 1, delay + 1);
    reset();
}

void TransientStage::reset()
{
    std::fill (delayLine.begin(), delayLine.end(), 0.0f);
    std::fill (grLine.begin(), grLine.end(), 0.0f);
    counter = 0;
    delayedOut = 0.0f;
    meanSquare = 0.0f;
    dqClear();
}

void TransientStage::setLookahead (int delaySamples, int windowSamples)
{
    delaySamples = std::clamp (delaySamples, 0, size - 2);
    windowSamples = std::clamp (windowSamples, 1, delaySamples + 1);

    if (delaySamples == delay && windowSamples == window)
        return;

    delay = delaySamples;
    window = windowSamples;
    rebuildWindow();
}

void TransientStage::setTransientPreserve (float amount)
{
    transientPreserve = std::clamp (amount, 0.0f, 1.0f);
}

void TransientStage::dqPush (float v, int64_t p)
{
    // Drop entries that are less restrictive (higher GR) than the new one
    while (dqCount > 0)
    {
        const int back = (dqHead + dqCount - 1) % size;
        if (dqVal[(size_t) back] < v)
            break;
        --dqCount;
    }
    const int slot = (dqHead + dqCount) % size;
    dqVal[(size_t) slot] = v;
    dqPos[(size_t) slot] = p;
    ++dqCount;
}

void TransientStage::dqExpire (int64_t oldestValid)
{
    while (dqCount > 0 && dqPos[(size_t) dqHead] < oldestValid)
    {
        dqHead = (dqHead + 1) % size;
        --dqCount;
    }
}

void TransientStage::rebuildWindow()
{
    // Re-seed the deque with the GR targets now inside the (new) window.
    dqClear();
    const int64_t last = counter - 1 - delay + window - 1; // newest index fed so far
    const int64_t first = std::max<int64_t> (0, last - window + 1);
    for (int64_t i = first; i <= last && i < counter; ++i)
        dqPush (grLine[(size_t) (i % size)], i);
}

float TransientStage::processSample (float inputSample, float detectSample, float ceilingLinear, float ceilingDB)
{
    const int64_t t = counter;
    const size_t slot = (size_t) (t % size);

    delayLine[slot] = inputSample;

    // Target GR (dB, <= 0); log only when over the ceiling
    const float absIn = std::abs (detectSample);
    meanSquare = detectSample * detectSample + (meanSquare - detectSample * detectSample) * msCoeff;
    float target = 0.0f;
    if (absIn > ceilingLinear)
    {
        const float levelDb = 20.0f * std::log10 (absIn);
        float preserve = transientPreserve;
        if (preserve > 0.0f)
        {
            const float crestDb = levelDb - 10.0f * std::log10 (std::max (meanSquare, 1.0e-12f));
            preserve *= std::clamp ((crestDb - kCrestLoDb) / (kCrestHiDb - kCrestLoDb), 0.0f, 1.0f);
        }
        target = (ceilingDB - levelDb) * (1.0f - preserve);
    }
    grLine[slot] = target;

    // The delayed output is sample (t - delay); its window is [t - delay, t - delay + window - 1].
    const int64_t outIdx = t - delay;
    const int64_t feedIdx = outIdx + window - 1;
    if (feedIdx >= 0)
        dqPush (grLine[(size_t) (feedIdx % size)], feedIdx);
    dqExpire (outIdx);

    delayedOut = outIdx >= 0 ? delayLine[(size_t) (outIdx % size)] : 0.0f;
    ++counter;

    return dqCount > 0 ? std::min (0.0f, dqVal[(size_t) dqHead]) : 0.0f;
}
