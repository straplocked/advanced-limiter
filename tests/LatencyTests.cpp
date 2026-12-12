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

namespace
{
    // Band-limited click (Hann-windowed sinc) centred on `pos`, peak `amp`,
    // well under the ceiling so the limiter never engages.
    juce::AudioBuffer<float> makeClick (int n, int pos, float amp)
    {
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        for (int k = -16; k <= 16; ++k)
        {
            double t = k * 0.9;
            double s = k == 0 ? 1.0 : std::sin (kPi * t) / (kPi * t);
            double w = 0.5 + 0.5 * std::cos (kPi * k / 17.0);
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, pos + k, (float) (amp * s * w));
        }
        return b;
    }

    int argMaxAbs (const float* x, int n)
    {
        int best = 0;
        for (int i = 1; i < n; ++i)
            if (std::abs (x[i]) > std::abs (x[best]))
                best = i;
        return best;
    }
}

class LatencyTest : public juce::UnitTest
{
public:
    LatencyTest() : juce::UnitTest ("Reported latency matches actual delay", "AdvancedLimiter") {}

    void runTest() override
    {
        const int n = 16384, pos = 4000;

        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            for (int os = 0; os < 5; ++os)
            {
                for (float la : { 0.05f, 2.0f, 5.0f })
                {
                    for (bool tp : { true, false })
                    {
                        for (int style : { 0, 7 })
                        {
                            Harness h (sr, 480);
                            h.set (ParamIDs::kOversample, (float) os);
                            h.set (ParamIDs::kLookahead, la);
                            h.set (ParamIDs::kTruePeak, tp ? 1.0f : 0.0f);
                            h.set (ParamIDs::kLimiterStyle, (float) style);
                            h.prepare();

                            const int reportedAtPrepare = h.proc->getLatencySamples();
                            auto out = h.run (makeClick (n, pos, 0.25f));
                            const int reported = h.proc->getLatencySamples();
                            const int actual = argMaxAbs (out.getReadPointer (0), n) - pos;

                            beginTest ("sr " + juce::String (sr) + " os " + juce::String (1 << os)
                                       + " la " + juce::String (la) + " tp " + juce::String ((int) tp)
                                       + " style " + juce::String (style));
                            if (actual != reported || reportedAtPrepare != reported)
                                logMessage ("   reported " + juce::String (reported) + " (at prepare "
                                            + juce::String (reportedAtPrepare) + "), actual " + juce::String (actual));
                            expectEquals (actual, reported, "latency mismatch");
                            expectEquals (reportedAtPrepare, reported, "latency not reported at prepareToPlay");
                        }
                    }
                }
            }
        }

        beginTest ("Latency follows Lookahead / Oversampling changes while playing");
        {
            Harness h (48000.0, 512);
            h.prepare();
            h.run (makeClick (4096, 1000, 0.25f));
            h.set (ParamIDs::kLookahead, 4.0f);
            h.set (ParamIDs::kOversample, 3.0f);
            h.run (makeClick (4096, 1000, 0.25f)); // change is applied during a short fade
            auto out = h.run (makeClick (n, pos, 0.25f));
            expectEquals (argMaxAbs (out.getReadPointer (0), n) - pos, h.proc->getLatencySamples());
            expectGreaterThan (h.proc->getLatencySamples(), 192);
        }

        beginTest ("Bypass keeps the reported delay (no time jump when toggling)");
        {
            Harness h (48000.0, 512);
            h.set (ParamIDs::kLookahead, 3.0f);
            h.prepare();
            h.run (makeClick (4096, 1000, 0.25f)); // settle latency
            h.set (ParamIDs::kBypass, 1.0f);
            auto out = h.run (makeClick (n, pos, 0.25f));
            expectEquals (argMaxAbs (out.getReadPointer (0), n) - pos, h.proc->getLatencySamples());
            expect (h.proc->getBypassParameter() != nullptr, "host bypass should map to the Bypass parameter");
        }

        beginTest ("Delta mode nulls when the limiter is idle");
        {
            Harness h (48000.0, 512);
            h.set (ParamIDs::kDelta, 1.0f);
            h.prepare();
            auto in = makeSine (48000.0, 440.0, 0.1, 48000);
            auto out = h.run (in);
            float resid = out.getMagnitude (0, 4800, 48000 - 4800);
            logMessage ("   delta residual " + juce::String (toDb (resid), 1) + " dBFS");
            expectLessOrEqual (toDb (resid), -100.0, "delta signal is not latency-aligned");
        }
    }
};

static LatencyTest latencyTest;
