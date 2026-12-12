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

#include <vector>
#include <cstdint>

/**
 * Lookahead peak stage.
 *
 * The audio is delayed by exactly `delaySamples`. The gain reduction returned
 * for the sample that readDelayed() yields is the minimum target GR over the
 * next `windowSamples` input samples starting at that delayed sample, so a
 * window shorter than the delay gives a later, sharper attack without changing
 * the latency. All buffers are allocated in prepare(); processing never allocates.
 */
class TransientStage
{
public:
    TransientStage() = default;

    void prepare (double sampleRate, int maxDelaySamples);
    void reset();

    /** delaySamples >= 0, 1 <= windowSamples <= max (1, delaySamples + 1). */
    void setLookahead (int delaySamples, int windowSamples);
    void setTransientPreserve (float amount); // 0-1

    /** Rate the stage runs at (the core's, possibly oversampled, rate). Only
        sets the transient detector's time constant; never allocates. */
    void setSampleRate (double sampleRate);

    /** Process one sample: returns gain reduction in dB (<= 0) for the delayed
        sample. `detectSample` drives the gain computer (the input itself, or an
        external sidechain); `inputSample` is what gets delayed. */
    float processSample (float inputSample, float detectSample, float ceilingLinear, float ceilingDB);

    /** The input delayed by exactly getDelaySamples(), valid after processSample(). */
    float readDelayed() const { return delayedOut; }

    int getDelaySamples() const { return delay; }

private:
    void rebuildWindow();

    std::vector<float> delayLine;
    std::vector<float> grLine;
    int size = 1;           // ring size (>= maxDelay + 2)
    int delay = 0;
    int window = 1;
    float transientPreserve = 0.0f;

    // Transient detector for the preserve amount: crest factor of the detect
    // signal (instantaneous level vs a 20 ms mean square). Sustained overshoot
    // (a bass note: crest ~3 dB) gets the full gain reduction here; only real
    // transients (crest >= kCrestHiDb) keep the style's transientPreserve.
    static constexpr float kCrestLoDb = 3.5f;
    static constexpr float kCrestHiDb = 6.0f;
    float msCoeff = 0.999f;
    float meanSquare = 0.0f;
    float delayedOut = 0.0f;
    int64_t counter = 0;    // index of the next input sample

    // Monotone (increasing GR) deque over a fixed ring: sliding-window minimum
    std::vector<float> dqVal;
    std::vector<int64_t> dqPos;
    int dqHead = 0, dqCount = 0;

    void dqClear() { dqHead = 0; dqCount = 0; }
    void dqPush (float v, int64_t p);
    void dqExpire (int64_t oldestValid);
};
