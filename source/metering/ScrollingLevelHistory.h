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
#include <cstdint>
#include <vector>

// One moment of the scrolling display (dB / LUFS).
struct ScrollingHistoryPoint
{
    float inputLevel = -100.0f;
    float outputLevel = -100.0f;
    float gainReduction = 0.0f;     // negative
    float momentary = -100.0f;
    float shortTerm = -100.0f;
    float integrated = -100.0f;

    // Combines two moments: no peak gets lost, loudness is the later one
    void merge (const ScrollingHistoryPoint& later)
    {
        inputLevel = std::max (inputLevel, later.inputLevel);
        outputLevel = std::max (outputLevel, later.outputLevel);
        gainReduction = std::min (gainReduction, later.gainReduction);
        momentary = later.momentary;
        shortTerm = later.shortTerm;
        integrated = later.integrated;
    }
};

// Level history at a fixed rate: the last two minutes in full, and everything
// since the last reset as an overview of limited size that gets coarser as it
// grows. UI thread only.
class ScrollingLevelHistory
{
public:
    static constexpr int kPointsPerSecond = 100;
    static constexpr int kRecentSize = 120 * kPointsPerSecond;
    static constexpr int kOverviewSize = 4096;

    ScrollingLevelHistory();

    void reset();
    void resetOverview();
    void push (const ScrollingHistoryPoint& point);

    // Everything between two ages in points (0 = newest), newestAge < oldestAge.
    // False when nothing that old exists.
    bool getRecent (int64_t newestAge, int64_t oldestAge, ScrollingHistoryPoint& result) const;

    int64_t getNumPushed() const { return total; }

    int getOverviewSize() const { return overviewCount; }
    const ScrollingHistoryPoint& getOverviewPoint (int index) const { return overview[(size_t) index]; }     // 0 = oldest
    int64_t getPointsPerOverviewStep() const { return overviewStride; }

private:
    std::vector<ScrollingHistoryPoint> recent, overview;
    int64_t total = 0;
    int overviewCount = 0;
    int64_t overviewStride = 1, overviewFill = 0;
};
