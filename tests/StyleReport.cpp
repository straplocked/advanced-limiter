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

// Opt-in measurement: `AdvancedLimiterTests styles`
// Bass distortion of every style: a 40 / 60 / 100 Hz sine driven 6 dB over the
// ceiling (so ~6 dB of steady gain reduction), THD (harmonics 2..15) of the
// settled output. Prints a Markdown table. Also used by StyleBassTest below.

#include "TestHelpers.h"
#include "dsp/LimiterStyle.h"

using namespace TestHelpers;

namespace StyleMeasure
{
    struct Result { double thdDb = -200.0; double grDb = 0.0; };

    /** THD of `x` (n samples, fundamental f0): Blackman-Harris window, energy
        in +-4 bins around each harmonic relative to the fundamental. */
    inline double thdDb (const float* x, int n, double sr, double f0)
    {
        constexpr int order = 16, size = 1 << order;
        jassert (n >= size);
        juce::dsp::FFT fft (order);
        std::vector<float> buf (2 * size, 0.0f);
        for (int i = 0; i < size; ++i)
        {
            const double a = 2.0 * kPi * i / (size - 1);
            const double w = 0.35875 - 0.48829 * std::cos (a) + 0.14128 * std::cos (2 * a) - 0.01168 * std::cos (3 * a);
            buf[(size_t) i] = (float) (x[n - size + i] * w);
        }
        fft.performFrequencyOnlyForwardTransform (buf.data());
        auto bandEnergy = [&] (double f)
        {
            const int k = (int) std::lround (f * size / sr);
            double e = 0.0;
            for (int j = std::max (1, k - 4); j <= std::min (size / 2, k + 4); ++j)
                e += (double) buf[(size_t) j] * buf[(size_t) j];
            return e;
        };
        const double fund = bandEnergy (f0);
        double harm = 0.0;
        for (int h = 2; h <= 15 && h * f0 < sr * 0.45; ++h)
            harm += bandEnergy (h * f0);
        return 10.0 * std::log10 (std::max (harm, 1e-30) / std::max (fund, 1e-30));
    }

    /** Sine at f0, 6 dB over a -1 dB ceiling, through the full plugin. */
    inline Result measure (int style, double f0, int oversample = 0, double sr = 48000.0)
    {
        Harness h (sr, 512);
        h.set (ParamIDs::kOutputLevel, -1.0f);
        h.set (ParamIDs::kInputGain, 6.0f);
        h.set (ParamIDs::kTruePeak, 1.0f);
        h.set (ParamIDs::kLimiterStyle, (float) style);
        h.set (ParamIDs::kOversample, (float) oversample);
        h.prepare();
        const int n = (int) (sr * 3.0);
        auto out = h.run (makeSine (sr, f0, std::pow (10.0, -1.0 / 20.0), n));
        Result r;
        r.thdDb = thdDb (out.getReadPointer (0), n, sr, f0);
        // Steady GR from the RMS of the last second vs the input sine (+5 dB, -1 dBFS peak * +6 dB)
        double rms = 0.0;
        const int len = (int) sr;
        for (int i = n - len; i < n; ++i)
            rms += (double) out.getSample (0, i) * out.getSample (0, i);
        rms = std::sqrt (rms / len);
        r.grDb = toDb (rms * std::sqrt (2.0)) - 5.0;
        return r;
    }
}

namespace StyleMeasure
{
    /** Drum loop (kick + snare with sharp attacks over a quiet pad), driven
        `driveDb` into a -1 dB ceiling. Returns the output crest factor
        (sample peak / RMS, dB) of the settled part: how much of the drums'
        punch a style keeps. */
    inline double drumCrestDb (int style, double driveDb = 6.0, double sr = 48000.0)
    {
        const int n = (int) (sr * 4.0);
        juce::AudioBuffer<float> in (2, n);
        juce::Random rng (3);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double bt = std::fmod (t, 0.5);
            const double kick = 0.9 * std::exp (-bt * 30.0) * std::sin (2.0 * kPi * (50.0 + 120.0 * std::exp (-bt * 50.0)) * bt);
            const double st = std::fmod (t + 0.25, 0.5);
            const double snare = 0.5 * std::exp (-st * 35.0) * (rng.nextFloat() * 2.0 - 1.0);
            const double pad = 0.05 * std::sin (2.0 * kPi * 330.0 * t);
            const float v = (float) ((kick + snare + pad) * std::pow (10.0, -1.0 / 20.0) / 1.1);
            in.setSample (0, i, v);
            in.setSample (1, i, v);
        }
        Harness h (sr, 512);
        h.set (ParamIDs::kOutputLevel, -1.0f);
        h.set (ParamIDs::kInputGain, (float) driveDb);
        h.set (ParamIDs::kTruePeak, 1.0f);
        h.set (ParamIDs::kLimiterStyle, (float) style);
        h.prepare();
        auto out = h.run (in);
        const int start = (int) sr;
        double rms = 0.0, peak = 0.0;
        for (int i = start; i < n; ++i)
        {
            const double v = out.getSample (0, i);
            rms += v * v;
            peak = std::max (peak, std::abs (v));
        }
        rms = std::sqrt (rms / (n - start));
        return toDb (peak) - toDb (rms);
    }
}

class StyleReport : public juce::UnitTest
{
public:
    StyleReport() : juce::UnitTest ("Style bass distortion report", "StyleReport") {}

    void runTest() override
    {
        beginTest ("THD at 40/60/100 Hz, 6 dB over the ceiling");
        const char* names[] = { "Transparent", "Punchy", "Dynamic", "Allround", "Modern", "Aggressive", "Bus", "Safe" };
        {
            juce::String table ("\n| Style | drum crest at 6 dB drive | at 12 dB drive |\n|---|---|---|\n");
            for (int style = 0; style < 8; ++style)
                table << "| " << names[style] << " | " << juce::String (StyleMeasure::drumCrestDb (style, 6.0), 2)
                      << " dB | " << juce::String (StyleMeasure::drumCrestDb (style, 12.0), 2) << " dB |\n";
            logMessage (table);
        }

        for (int os : { 0, 2 })
        {
            juce::String table;
            table << "\n| Style (" << (os == 0 ? "1x" : "4x") << ") | 40 Hz | 60 Hz | 100 Hz | GR at 60 Hz |\n|---|---|---|---|---|\n";
            for (int style = 0; style < 8; ++style)
            {
                table << "| " << names[style];
                double gr60 = 0.0;
                for (double f : { 40.0, 60.0, 100.0 })
                {
                    auto r = StyleMeasure::measure (style, f, os);
                    if (f == 60.0)
                        gr60 = r.grDb;
                    table << " | " << juce::String (r.thdDb, 1) << " dB (" << juce::String (100.0 * std::pow (10.0, r.thdDb / 20.0), 2) << " %)";
                }
                table << " | " << juce::String (gr60, 1) << " dB |\n";
            }
            logMessage (table);
        }
    }
};

static StyleReport styleReport;

/** Regression guard for the transient-preserve fix (TransientStage crest gate). */
class StyleBassTest : public juce::UnitTest
{
public:
    StyleBassTest() : juce::UnitTest ("Styles: bass distortion and drum character", "AdvancedLimiter") {}

    void runTest() override
    {
        // Before the crest gate, every style handed (transientPreserve x 100) %
        // of a sustained bass overshoot to the fast final stage: 4..20 % THD at
        // 60 Hz with 6 dB GR. Now sustained overshoot gets the full core GR.
        // Limits: measured value + ~3 dB.
        const double maxThd60[8] = { -44.0, -32.0, -49.0, -42.0, -32.0, -24.0, -52.0, -47.0 };
        // Drum crest at 6 dB drive before the change: transients must keep it.
        const double drumCrest6[8] = { 14.88, 13.63, 14.62, 14.38, 14.73, 14.38, 14.57, 14.70 };

        for (int style = 0; style < 8; ++style)
        {
            beginTest ("style " + juce::String (style));
            const auto r = StyleMeasure::measure (style, 60.0);
            expectLessOrEqual (r.thdDb, maxThd60[style], "60 Hz THD at 6 dB GR");
            expectWithinAbsoluteError (r.grDb, -6.0, 0.3, "the core should take the sustained GR");
            expectWithinAbsoluteError (StyleMeasure::drumCrestDb (style, 6.0), drumCrest6[style], 0.15,
                                       "drum transients changed");
        }
    }
};

static StyleBassTest styleBassTest;
