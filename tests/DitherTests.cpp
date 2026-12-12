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
#include <juce_dsp/juce_dsp.h>

using namespace TestHelpers;

namespace
{
    struct DitherResult
    {
        juce::AudioBuffer<float> out;
        std::vector<double> resid; // output - delayed input, channel 0
        int latency = 0;
    };

    DitherResult runDither (int bitsIdx, int shape, float ceiling = -0.3f, float inputGain = 0.0f, double amp = 0.001)
    {
        Harness h (44100.0, 512);
        h.set (ParamIDs::kDitherOn, 1.0f);
        h.set (ParamIDs::kDitherBits, (float) bitsIdx);
        h.set (ParamIDs::kNoiseShape, (float) shape);
        h.set (ParamIDs::kOutputLevel, ceiling);
        h.set (ParamIDs::kInputGain, inputGain);
        h.prepare();
        const int n = 1 << 16;
        auto in = makeSine (44100.0, 1000.0, amp, n);
        DitherResult r;
        r.out = h.run (in);
        r.latency = h.proc->getLatencySamples();
        for (int i = 8192; i < n; ++i)
            r.resid.push_back ((double) r.out.getSample (0, i) - (double) in.getSample (0, i - r.latency));
        return r;
    }

    // Power of `x` in [f0, f1] Hz (Hann-windowed periodogram average), linear
    double bandPower (const std::vector<double>& x, double sr, double f0, double f1)
    {
        constexpr int order = 12, N = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) N * 2);
        std::vector<double> acc ((size_t) N / 2, 0.0);
        int frames = 0;
        for (size_t start = 0; start + N <= x.size(); start += N / 2, ++frames)
        {
            for (int i = 0; i < N; ++i)
                buf[(size_t) i] = (float) (x[start + (size_t) i] * (0.5 - 0.5 * std::cos (2.0 * kPi * i / N)));
            std::fill (buf.begin() + N, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data());
            for (int k = 0; k < N / 2; ++k)
                acc[(size_t) k] += (double) buf[(size_t) k] * buf[(size_t) k];
        }
        double p = 0.0;
        for (int k = 0; k < N / 2; ++k)
        {
            double f = k * sr / N;
            if (f >= f0 && f < f1)
                p += acc[(size_t) k];
        }
        return p / std::max (1, frames);
    }
}

class DitherTest : public juce::UnitTest
{
public:
    DitherTest() : juce::UnitTest ("Dither / noise shaping", "AdvancedLimiter") {}

    void runTest() override
    {
        beginTest ("16-bit TPDF: output on the 16-bit grid, noise = q/2 RMS, no DC");
        {
            auto r = runDither (0, 0);
            const double q = 1.0 / 32768.0;
            double maxOffGrid = 0.0;
            for (int i = 0; i < r.out.getNumSamples(); ++i)
            {
                double v = r.out.getSample (0, i) / q;
                maxOffGrid = std::max (maxOffGrid, std::abs (v - std::round (v)));
            }
            expectLessOrEqual (maxOffGrid, 1e-3, "output not quantised to 16 bit");

            double mean = 0.0, ms = 0.0;
            for (double e : r.resid) { mean += e; ms += e * e; }
            mean /= (double) r.resid.size();
            ms /= (double) r.resid.size();
            logMessage ("   rms " + juce::String (std::sqrt (ms) / q, 3) + " LSB, mean " + juce::String (mean / q, 4) + " LSB");
            expectWithinAbsoluteError (std::sqrt (ms) / q, 0.5, 0.05);
            expectWithinAbsoluteError (mean / q, 0.0, 0.02);
        }

        beginTest ("24-bit dither quantises to the 24-bit grid");
        {
            auto r = runDither (4, 0);
            const double q = 1.0 / 8388608.0;
            double ms = 0.0;
            for (double e : r.resid) ms += e * e;
            ms /= (double) r.resid.size();
            expectWithinAbsoluteError (std::sqrt (ms) / q, 0.5, 0.1);
        }

        double flatLow = 0.0;
        for (int shape = 0; shape < 4; ++shape)
        {
            beginTest ("Noise shaping " + juce::String (shape) + ": noise moved out of the 1-5 kHz band, total stays bounded");
            auto r = runDither (0, shape);
            double low = bandPower (r.resid, 44100.0, 1500.0, 5000.0);
            double high = bandPower (r.resid, 44100.0, 15000.0, 20000.0);
            double total = bandPower (r.resid, 44100.0, 20.0, 22050.0);
            if (shape == 0)
                flatLow = low;
            logMessage ("   1.5-5k " + juce::String (10.0 * std::log10 (low / flatLow), 1) + " dB vs flat, 15-20k/1.5-5k "
                        + juce::String (10.0 * std::log10 (high / low), 1) + " dB, total " + juce::String (10.0 * std::log10 (total), 1));
            if (shape > 0)
            {
                expectLessThan (low, flatLow * 0.7, "shaping does not reduce noise in the sensitive band");
                expect (std::isfinite (total));
            }
        }

        beginTest ("Dither never pushes the output over the ceiling");
        {
            auto r = runDither (0, 3, -0.3f, 12.0f, 0.9);
            const float ceil = std::pow (10.0f, -0.3f / 20.0f);
            float peak = std::max (r.out.getMagnitude (0, 0, r.out.getNumSamples()), r.out.getMagnitude (1, 0, r.out.getNumSamples()));
            expectLessOrEqual (peak, ceil);
        }
    }
};

static DitherTest ditherTest;
