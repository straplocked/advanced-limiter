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
#include "metering/LevelMeterData.h"

using namespace TestHelpers;

namespace
{
    struct Segment { double seconds; double dbfs; };

    /** Synthesises EBU Tech 3341/3342 style stereo 1 kHz sine programmes
        and feeds them through LevelMeterData exactly as the engine does. */
    LimiterMeterFrame measure (double sr, std::initializer_list<Segment> segs, int block, double freq = 1000.0)
    {
        LevelMeterData meter;
        meter.prepare (sr);

        juce::AudioBuffer<float> buf (2, block);
        long long idx = 0;
        for (auto s : segs)
        {
            const long long total = (long long) std::llround (s.seconds * sr);
            const double amp = std::pow (10.0, s.dbfs / 20.0);
            for (long long done = 0; done < total;)
            {
                const int n = (int) std::min<long long> (block, total - done);
                buf.setSize (2, n, false, false, true);
                for (int i = 0; i < n; ++i)
                {
                    float v = (float) (amp * std::sin (2.0 * kPi * freq * (double) (idx + i) / sr));
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                meter.pushOutputLevel (buf);
                done += n;
                idx += n;
            }
        }
        meter.swapAndCache();
        return meter.getLatestFrame();
    }

    // |H(f)| of the BS.1770-4 K-weighting filter using the 48 kHz reference coefficients
    double kWeightDb48k (double f)
    {
        const double w = 2.0 * kPi * f / 48000.0;
        auto mag = [w] (double b0, double b1, double b2, double a1, double a2)
        {
            std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
            return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
        };
        double h = mag (1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585)
                 * mag (1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621);
        return 20.0 * std::log10 (h);
    }
}

class LoudnessMeterTest : public juce::UnitTest
{
public:
    LoudnessMeterTest() : juce::UnitTest ("EBU R128 loudness meter (Tech 3341/3342)", "AdvancedLimiter") {}

    void runTest() override
    {
        for (double sr : { 44100.0, 48000.0 })
        {
            for (int block : { 64, 512, 4096 })
            {
                const juce::String tag = " (sr " + juce::String (sr) + ", block " + juce::String (block) + ")";

                beginTest ("3341 case 1: -23 dBFS sine reads -23 LUFS M/S/I" + tag);
                {
                    auto f = measure (sr, { { 20.0, -23.0 } }, block);
                    expectWithinAbsoluteError ((double) f.momentaryLUFS, -23.0, 0.1);
                    expectWithinAbsoluteError ((double) f.shortTermLUFS, -23.0, 0.1);
                    expectWithinAbsoluteError ((double) f.integratedLUFS, -23.0, 0.1);
                }

                beginTest ("3341 case 2: -33 dBFS sine reads -33 LUFS" + tag);
                {
                    auto f = measure (sr, { { 20.0, -33.0 } }, block);
                    expectWithinAbsoluteError ((double) f.integratedLUFS, -33.0, 0.1);
                }

                beginTest ("3341 case 3: relative gate, -36/-23/-36 -> I = -23" + tag);
                {
                    auto f = measure (sr, { { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 } }, block);
                    logMessage ("   I = " + juce::String (f.integratedLUFS, 2));
                    expectWithinAbsoluteError ((double) f.integratedLUFS, -23.0, 0.1);
                }

                beginTest ("3341 case 4: absolute + relative gate -> I = -23" + tag);
                {
                    auto f = measure (sr, { { 10.0, -72.0 }, { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 }, { 10.0, -72.0 } }, block);
                    logMessage ("   I = " + juce::String (f.integratedLUFS, 2));
                    expectWithinAbsoluteError ((double) f.integratedLUFS, -23.0, 0.1);
                }

                beginTest ("3342 case 1: -20/-30 -> LRA 10 LU" + tag);
                {
                    auto f = measure (sr, { { 20.0, -20.0 }, { 20.0, -30.0 } }, block);
                    logMessage ("   LRA = " + juce::String (f.lra, 2));
                    expectWithinAbsoluteError ((double) f.lra, 10.0, 1.0);
                }

                beginTest ("3342 case 2: -20/-15 -> LRA 5 LU" + tag);
                {
                    auto f = measure (sr, { { 20.0, -20.0 }, { 20.0, -15.0 } }, block);
                    logMessage ("   LRA = " + juce::String (f.lra, 2));
                    expectWithinAbsoluteError ((double) f.lra, 5.0, 1.0);
                }

                beginTest ("3342 case 3: -40/-20 -> LRA 20 LU" + tag);
                {
                    auto f = measure (sr, { { 20.0, -40.0 }, { 20.0, -20.0 } }, block);
                    expectWithinAbsoluteError ((double) f.lra, 20.0, 1.0);
                }

                beginTest ("3342 case 4: -50/-35/-20/-35/-50 -> LRA 15 LU" + tag);
                {
                    auto f = measure (sr, { { 20.0, -50.0 }, { 20.0, -35.0 }, { 20.0, -20.0 }, { 20.0, -35.0 }, { 20.0, -50.0 } }, block);
                    logMessage ("   LRA = " + juce::String (f.lra, 2));
                    expectWithinAbsoluteError ((double) f.lra, 15.0, 1.0);
                }
            }

            beginTest ("K-weighting matches BS.1770-4 response at 100 Hz / 4 kHz / 10 kHz (sr " + juce::String (sr) + ")");
            for (double f : { 100.0, 4000.0, 10000.0 })
            {
                auto fr = measure (sr, { { 5.0, -20.0 } }, 512, f);
                const double expected = -20.0 - 0.691 + kWeightDb48k (f);
                // stereo sine at A dBFS: L = -0.691 + 10log10(2 * A^2/2 * |H|^2) = A - 0.691 + |H|dB
                logMessage ("   " + juce::String (f) + " Hz: M = " + juce::String (fr.momentaryLUFS, 3)
                            + ", expected " + juce::String (expected, 3));
                expectWithinAbsoluteError ((double) fr.momentaryLUFS, expected, 0.05);
            }
        }
    }
};

static LoudnessMeterTest loudnessMeterTest;
