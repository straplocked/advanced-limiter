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

#include <cmath>
#include <array>
#include <algorithm>

/**
 * @file TruePeakDetector.h
 * @brief ITU-R BS.1770-4 compliant true peak detector using 4x oversampling.
 *
 * Uses the polyphase FIR interpolation filter from ITU-R BS.1770-4 Annex 2
 * (12 taps per phase, 4 phases = 48 taps) and returns the largest magnitude of
 * the four interpolated points for each input sample. Used for metering; the
 * limiter's own true-peak stage uses a finer 8x detector (see TruePeakLimiter).
 */
class TruePeakDetector
{
public:
    TruePeakDetector() = default;

    void prepare (double /*sampleRate*/)
    {
        reset();
    }

    void reset()
    {
        history.fill (0.0f);
        historyPos = 0;
        currentTruePeak = 0.0f;
    }

    /**
     * Process a single sample and return the true peak (linear) of
     * the 4x oversampled signal for this input sample.
     */
    float processSample (float sample)
    {
        // Push sample into history buffer
        history[(size_t) historyPos] = sample;
        historyPos = (historyPos + 1) % kHistorySize;

        float peak = 0.0f;

        // Evaluate each of the 4 polyphase sub-filters
        for (int phase = 0; phase < 4; ++phase)
        {
            float sum = 0.0f;
            for (int tap = 0; tap < kTapsPerPhase; ++tap)
            {
                int idx = (historyPos - 1 - tap + kHistorySize * 2) % kHistorySize;
                sum += history[(size_t) idx] * kCoeffs[phase][tap];
            }
            float absSample = std::fabs (sum);
            if (absSample > peak)
                peak = absSample;
        }

        currentTruePeak = peak;
        return peak;
    }

    float getCurrentTruePeak() const { return currentTruePeak; }

    static constexpr int kTapsPerPhase = 12;
    static constexpr int kHistorySize = 12;

    // ITU-R BS.1770-4 Annex 2 interpolation filter (48 taps, 4 phases x 12).
    // Phases 2 and 3 are the time-reversed phases 1 and 0.
    static constexpr float kCoeffs[4][kTapsPerPhase] = {
        {  0.0017089843750f,  0.0109863281250f, -0.0196533203125f,  0.0332031250000f,
          -0.0594482421875f,  0.1373291015625f,  0.9721679687500f, -0.1022949218750f,
           0.0476074218750f, -0.0266113281250f,  0.0148925781250f, -0.0083007812500f },
        { -0.0291748046875f,  0.0292968750000f, -0.0517578125000f,  0.0891113281250f,
          -0.1665039062500f,  0.4650878906250f,  0.7797851562500f, -0.2003173828125f,
           0.1015625000000f, -0.0582275390625f,  0.0330810546875f, -0.0189208984375f },
        { -0.0189208984375f,  0.0330810546875f, -0.0582275390625f,  0.1015625000000f,
          -0.2003173828125f,  0.7797851562500f,  0.4650878906250f, -0.1665039062500f,
           0.0891113281250f, -0.0517578125000f,  0.0292968750000f, -0.0291748046875f },
        { -0.0083007812500f,  0.0148925781250f, -0.0266113281250f,  0.0476074218750f,
          -0.1022949218750f,  0.9721679687500f,  0.1373291015625f, -0.0594482421875f,
           0.0332031250000f, -0.0196533203125f,  0.0109863281250f,  0.0017089843750f }
    };

private:
    std::array<float, kHistorySize> history {};
    int historyPos = 0;
    float currentTruePeak = 0.0f;
};
