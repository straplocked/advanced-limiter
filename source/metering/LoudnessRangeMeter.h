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

#include <algorithm>
#include <array>
#include <cmath>

/**
 * @file LoudnessRangeMeter.h
 * @brief EBU Tech 3342 Loudness Range (LRA).
 *
 * Fed with one short-term (3 s) loudness value every 100 ms by LoudnessMeter.
 * Values are kept in a 0.01 LU histogram, so memory and CPU are constant for any
 * programme length and nothing is allocated on the audio thread:
 *   absolute gate -70 LUFS, relative gate -20 LU below the power average of the
 *   absolute-gated values, LRA = 95th - 10th percentile.
 */
class LoudnessRangeMeter
{
public:
    static constexpr double kMinLufs = -70.0;
    static constexpr double kMaxLufs = 10.0;
    static constexpr double kBinWidth = 0.01;
    static constexpr int kNumBins = (int) ((kMaxLufs - kMinLufs) / kBinWidth);

    void reset()
    {
        counts.fill (0);
        totalCount = 0;
        totalPower = 0.0;
        lra = 0.0f;
    }

    void addShortTerm (double lufs)
    {
        if (! (lufs > kMinLufs))
            return;
        counts[(size_t) binOf (lufs)]++;
        totalCount++;
        totalPower += std::pow (10.0, (lufs + 0.691) / 10.0);
        update();
    }

    float getLRA() const { return lra; }

    static int binOf (double lufs)
    {
        return std::clamp ((int) std::floor ((lufs - kMinLufs) / kBinWidth), 0, kNumBins - 1);
    }

private:
    void update()
    {
        if (totalCount < 2)
        {
            lra = 0.0f;
            return;
        }

        const double relGate = -0.691 + 10.0 * std::log10 (totalPower / (double) totalCount) - 20.0;
        const int firstBin = binOf (relGate) + 1;   // values strictly above the gate

        long long n = 0;
        for (int b = firstBin; b < kNumBins; ++b)
            n += counts[(size_t) b];
        if (n < 2)
        {
            lra = 0.0f;
            return;
        }

        const long long lowRank = (long long) std::floor (0.10 * (double) (n - 1));
        const long long highRank = (long long) std::floor (0.95 * (double) (n - 1));
        double low = 0.0, high = 0.0;
        long long seen = 0;
        bool haveLow = false;
        for (int b = firstBin; b < kNumBins; ++b)
        {
            const long long c = counts[(size_t) b];
            if (c == 0)
                continue;
            if (! haveLow && seen + c > lowRank)
            {
                low = kMinLufs + (b + 0.5) * kBinWidth;
                haveLow = true;
            }
            if (seen + c > highRank)
            {
                high = kMinLufs + (b + 0.5) * kBinWidth;
                break;
            }
            seen += c;
        }
        lra = (float) std::max (0.0, high - low);
    }

    std::array<int, kNumBins> counts {};
    long long totalCount = 0;
    double totalPower = 0.0;
    float lra = 0.0f;
};
