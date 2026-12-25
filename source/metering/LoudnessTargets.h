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
#include <cmath>

/**
 * Loudness delivery targets (the Loudness Target parameter) and the
 * "gain to target" estimate shown next to the loudness readouts.
 *
 * The order is the parameter's choice order and is part of saved state:
 * only ever append new entries.
 */
namespace LoudnessTargets
{
    struct Preset
    {
        const char* name;        // parameter / menu text
        const char* shortName;   // compact label for the loudness bar
        float lufs;              // integrated loudness target (LUFS / LKFS)
        float maxTruePeakDb;     // the delivery spec's true-peak maximum (dBTP)
    };

    inline constexpr std::array<Preset, 7> kPresets = { {
        { "Off",                           "Off",          0.0f,   0.0f },
        { "-23 LUFS (EBU R128)",           "EBU R128",   -23.0f,  -1.0f },
        { "-16 LUFS (Apple Music)",        "Apple",      -16.0f,  -1.0f },
        { "-14 LUFS (Spotify / YouTube)",  "Spotify/YT", -14.0f,  -1.0f },
        { "-24 LKFS (ATSC A/85)",          "ATSC",       -24.0f,  -2.0f },
        { "-9 LUFS (CD / club)",           "CD",          -9.0f,  -0.1f },
        { "Custom",                        "custom",     -14.0f,  -1.0f },
    } };

    inline constexpr int kNumPresets = (int) kPresets.size();

    inline bool isActive (int index) noexcept { return index > 0 && index < kNumPresets; }

    inline constexpr int kCustom = kNumPresets - 1;
    inline constexpr float kMinCustom = -36.0f, kMaxCustom = -5.0f, kDefaultCustom = -14.0f;

    inline const Preset& get (int index) noexcept
    {
        return kPresets[(size_t) (index >= 0 && index < kNumPresets ? index : 0)];
    }

    /** The target in LUFS, with the user's own value for "Custom". */
    inline float lufs (int index, float customLufs) noexcept
    {
        return index == kCustom ? customLufs : get (index).lufs;
    }

    /** Readings at or below this are "no measurement yet" (gated / silence). */
    inline constexpr float kNoReading = -99.0f;

    /** Within +-kOnTargetLU of the target counts as "on target". */
    inline constexpr float kOnTargetLU = 1.0f;

    enum class Status { noReading, below, onTarget, above };

    inline Status status (float integratedLufs, float targetLufs) noexcept
    {
        if (! (integratedLufs > kNoReading))
            return Status::noReading;
        const float diff = integratedLufs - targetLufs;
        if (std::abs (diff) <= kOnTargetLU)
            return Status::onTarget;
        return diff > 0.0f ? Status::above : Status::below;
    }

    struct GainEstimate
    {
        bool valid = false;
        float gainDb = 0.0f;       // input gain change that reaches the target
        bool atLeast = false;      // limiting: the change needed is at least this large
    };

    /** How much the Input Gain would have to change for the integrated output
        loudness to reach `targetLufs`.

        Below the ceiling the limiter is a unity gain, so loudness follows the
        input gain 1:1 and the estimate is exact. While it is limiting
        (average GR deeper than `limitingThresholdDb`), part of any input gain
        change is absorbed by the gain reduction changing with it (more drive,
        more GR; less drive, less GR), so the change actually needed is larger
        in magnitude than the estimate: it is flagged "at least". Applying the
        estimate repeatedly converges on the target. */
    inline GainEstimate gainToTarget (float integratedLufs, float targetLufs, float averageGrDb,
                                      float limitingThresholdDb = -0.5f) noexcept
    {
        GainEstimate e;
        if (! (integratedLufs > kNoReading))
            return e;
        e.valid = true;
        e.gainDb = targetLufs - integratedLufs;
        e.atLeast = averageGrDb < limitingThresholdDb && std::abs (e.gainDb) > 0.05f;
        return e;
    }

    /** True when the plugin's output ceiling is above the target's
        delivery true-peak maximum. */
    inline bool ceilingExceedsSpec (int index, float ceilingDb) noexcept
    {
        return isActive (index) && ceilingDb > get (index).maxTruePeakDb + 1e-3f;
    }
}
