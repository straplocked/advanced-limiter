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

#include <array>

// What the level meter and the scrolling display show. The order is saved with
// the session: only append.
namespace MeterScales
{
    struct Scale
    {
        const char* name;
        float range;            // dB shown below full scale
        float labelOffset;      // K-system: the label 0 sits this far below full scale
    };

    inline constexpr std::array<Scale, 7> kScales = { {
        { "16 dB",    16.0f,  0.0f },
        { "32 dB",    32.0f,  0.0f },
        { "48 dB",    48.0f,  0.0f },
        { "K-12",     36.0f, 12.0f },
        { "K-14",     38.0f, 14.0f },
        { "K-20",     44.0f, 20.0f },
        { "Loudness", 36.0f,  0.0f },
    } };

    inline constexpr int kLoudness = 6;

    inline const Scale& get (int index) noexcept
    {
        return kScales[(size_t) (index >= 0 && index < (int) kScales.size() ? index : 1)];
    }

    inline bool isKSystem (int index) noexcept { return get (index).labelOffset > 0.0f; }

    /** Distance between two grid lines. */
    inline float gridStep (int index) noexcept { return get (index).range <= 16.0f ? 2.0f : get (index).range <= 38.0f ? 4.0f : 6.0f; }

    /** First grid line below full scale, so that the label 0 is on the grid. */
    inline float firstGridLine (int index) noexcept
    {
        const float step = gridStep (index), offset = get (index).labelOffset;
        return -(offset - step * (float) (int) (offset / step));
    }
}
