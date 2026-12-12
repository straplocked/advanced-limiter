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

#include "TestHelpers.h"

using namespace TestHelpers;

/** CPU benchmark (not part of the default run): `AdvancedLimiterTests bench`.
    Reports processing time as a percentage of real time (one core). */
class BenchmarkTest : public juce::UnitTest
{
public:
    BenchmarkTest() : juce::UnitTest ("Benchmark", "Benchmark") {}

    void runTest() override
    {
        beginTest ("48 kHz stereo, 256-sample blocks, ~6 dB gain reduction");
        const double sr = 48000.0;
        const int n = (int) sr * 10;
        juce::AudioBuffer<float> in (2, n);
        juce::Random rng (3);
        float lp[2] = { 0, 0 };
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
            {
                lp[ch] = 0.9f * lp[ch] + 0.1f * (rng.nextFloat() * 2.0f - 1.0f);
                in.setSample (ch, i, lp[ch] * 3.0f);
            }

        for (int os = 0; os <= 4; ++os)
        {
            for (int style : { 0, 2 })
            {
                Harness h (sr, 256);
                h.set (ParamIDs::kOversample, (float) os);
                h.set (ParamIDs::kLimiterStyle, (float) style);
                h.set (ParamIDs::kInputGain, 6.0f);
                h.prepare();
                h.run (in, 256); // warm-up
                const auto t0 = juce::Time::getHighResolutionTicks();
                h.run (in, 256);
                const double secs = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                logMessage ("   os " + juce::String (1 << os) + "x style " + juce::String (style) + ": "
                            + juce::String (100.0 * secs / 10.0, 2) + " % of one core");
            }
        }
    }
};

static BenchmarkTest benchmarkTest;
