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

#include "ScrollingLevelHistory.h"

ScrollingLevelHistory::ScrollingLevelHistory()
{
    recent.resize ((size_t) kRecentSize);
    overview.resize ((size_t) kOverviewSize);
}

void ScrollingLevelHistory::reset()
{
    total = 0;
    resetOverview();
}

void ScrollingLevelHistory::resetOverview()
{
    overviewCount = 0;
    overviewStride = 1;
    overviewFill = 0;
}

void ScrollingLevelHistory::push (const ScrollingHistoryPoint& point)
{
    recent[(size_t) (total % kRecentSize)] = point;
    ++total;

    if (overviewFill == 0)
    {
        if (overviewCount == kOverviewSize)
        {
            // Full: every two steps become one
            for (int i = 0; i < kOverviewSize / 2; ++i)
            {
                auto merged = overview[(size_t) (2 * i)];
                merged.merge (overview[(size_t) (2 * i + 1)]);
                overview[(size_t) i] = merged;
            }
            overviewCount = kOverviewSize / 2;
            overviewStride *= 2;
        }
        overview[(size_t) overviewCount++] = point;
    }
    else
    {
        overview[(size_t) (overviewCount - 1)].merge (point);
    }
    if (++overviewFill >= overviewStride)
        overviewFill = 0;
}

bool ScrollingLevelHistory::getRecent (int64_t newestAge, int64_t oldestAge, ScrollingHistoryPoint& result) const
{
    const int64_t available = std::min<int64_t> (total, kRecentSize);
    newestAge = std::max<int64_t> (0, newestAge);
    oldestAge = std::min (available, std::max (oldestAge, newestAge + 1));
    if (newestAge >= available)
        return false;

    result = recent[(size_t) ((total - oldestAge) % kRecentSize)];
    for (int64_t age = oldestAge - 1; age > newestAge; --age)
        result.merge (recent[(size_t) ((total - age) % kRecentSize)]);
    return true;
}
