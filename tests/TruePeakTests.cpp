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
#include "dsp/TruePeakDetector.h"
#include "dsp/LimiterStyle.h"

using namespace TestHelpers;

namespace
{
    // Inter-sample-peak torture signals, all with sample peaks <= 0 dBFS
    juce::AudioBuffer<float> makeIspSignal (int which, double sr, int n)
    {
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (1234 + which);

        for (int i = 0; i < n; ++i)
        {
            float l = 0.0f, r = 0.0f;
            switch (which)
            {
                case 0: // fs/4 sine at 45 degrees: samples +-1, true peak +3.01 dBTP
                    l = r = (float) (std::sqrt (2.0) * std::sin (kPi * 0.5 * i + kPi * 0.25));
                    break;
                case 1: // random +-1 square-ish bit stream (worst-case ISPs)
                {
                    static float last[2] = { 1.0f, 1.0f };
                    if (rng.nextFloat() < 0.35f) last[0] = -last[0];
                    if (rng.nextFloat() < 0.35f) last[1] = -last[1];
                    l = last[0]; r = last[1];
                    break;
                }
                case 2: // loud white noise (heavy limiting)
                    l = rng.nextFloat() * 2.0f - 1.0f;
                    r = rng.nextFloat() * 2.0f - 1.0f;
                    break;
                default: // bass + near-Nyquist content (anti-phase in R)
                {
                    double t = i / sr;
                    double hf = 0.5 * std::sin (2.0 * kPi * 0.4 * sr * t + 0.3);
                    double lf = 0.5 * std::sin (2.0 * kPi * 80.0 * t);
                    l = (float) (lf + hf);
                    r = (float) (lf - hf);
                    break;
                }
            }
            b.setSample (0, i, l);
            b.setSample (1, i, r);
        }

        // Band-limit the broadband signals to 0.45 fs (20 kHz at 44.1 kHz, like
        // real programme material), then renormalise to a 0 dBFS sample peak.
        if (which == 1 || which == 2)
        {
            constexpr int half = 63;
            std::vector<double> h (2 * half + 1);
            for (int k = -half; k <= half; ++k)
            {
                double t = (double) k;
                double s = k == 0 ? 0.9 : std::sin (kPi * 0.9 * t) / (kPi * t);
                double w = 0.42 + 0.5 * std::cos (kPi * k / (half + 1)) + 0.08 * std::cos (2.0 * kPi * k / (half + 1));
                h[(size_t) (k + half)] = s * w;
            }
            juce::AudioBuffer<float> f (2, n);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* x = b.getReadPointer (ch);
                for (int i = 0; i < n; ++i)
                {
                    double acc = 0.0;
                    for (int k = -half; k <= half; ++k)
                        if (i - k >= 0 && i - k < n)
                            acc += x[i - k] * h[(size_t) (k + half)];
                    f.setSample (ch, i, (float) acc);
                }
            }
            const float peak = std::max (f.getMagnitude (0, 0, n), f.getMagnitude (1, 0, n));
            f.applyGain (1.0f / peak);
            return f;
        }
        return b;
    }

    // ITU-R BS.1770-4 true-peak reading (the meter mastering specs refer to)
    double bs1770TruePeakDb (const float* x, int n, int startAt)
    {
        TruePeakDetector d;
        d.prepare (48000.0);
        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float p = d.processSample (x[i]);
            if (i >= startAt)
                peak = std::max (peak, p);
        }
        return toDb (peak);
    }
}

class TruePeakCeilingTest : public juce::UnitTest
{
public:
    TruePeakCeilingTest() : juce::UnitTest ("True-peak ceiling is held", "AdvancedLimiter") {}

    void runTest() override
    {
        // Tolerance against an independent 8x reference interpolator.
        constexpr double kToleranceDb = 0.03;
        constexpr float kCeiling = -1.0f;

        for (double sr : { 44100.0, 96000.0 })
        {
            for (int os : { 0, 2 })
            {
                for (int style = 0; style < 8; ++style)
                {
                    for (bool ms : { false, true })
                    {
                        if (ms && style % 3 != 0)
                            continue; // keep runtime sane: M/S on a subset of styles

                        beginTest ("sr " + juce::String (sr) + " os " + juce::String (os)
                                   + " style " + juce::String (style) + (ms ? " M/S" : " L/R"));

                        double worst = -200.0, worstBs1770 = -200.0;
                        int worstSignal = -1;
                        for (int sig = 0; sig < 4; ++sig)
                        {
                            Harness h (sr, 512);
                            h.set (ParamIDs::kOutputLevel, kCeiling);
                            h.set (ParamIDs::kInputGain, 6.0f);
                            h.set (ParamIDs::kTruePeak, 1.0f);
                            h.set (ParamIDs::kLimiterStyle, (float) style);
                            h.set (ParamIDs::kOversample, (float) os);
                            h.set (ParamIDs::kChannelMode, ms ? 1.0f : 0.0f);
                            h.prepare();

                            const int n = (int) (sr * 0.5);
                            auto out = h.run (makeIspSignal (sig, sr, n));
                            const int skip = (int) (sr * 0.05); // skip input-gain ramp-in
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                double tp = toDb (referenceTruePeak (out.getReadPointer (ch), n, skip));
                                if (tp > worst) { worst = tp; worstSignal = sig; }
                                worstBs1770 = std::max (worstBs1770, bs1770TruePeakDb (out.getReadPointer (ch), n, skip));
                            }
                        }

                        logMessage ("   worst true peak " + juce::String (worst, 3) + " dBTP (signal "
                                    + juce::String (worstSignal) + "), BS.1770 meter " + juce::String (worstBs1770, 3)
                                    + ", ceiling " + juce::String (kCeiling));
                        // Includes the clipping styles at 1x: their clip distortion is
                        // band-limited, so nothing reaches the 0.47-0.5 fs band the
                        // limiter's detector cannot see.
                        expectLessOrEqual (worst, (double) kCeiling + kToleranceDb,
                                           "true peak exceeds ceiling (8x reference)");
                        expectLessOrEqual (worstBs1770, (double) kCeiling + 0.01,
                                           "true peak exceeds ceiling (BS.1770-4 meter)");
                    }
                }
            }
        }

        beginTest ("Sample-peak mode (True Peak off) holds the sample ceiling exactly");
        {
            Harness h (48000.0, 256);
            h.set (ParamIDs::kOutputLevel, -0.5f);
            h.set (ParamIDs::kInputGain, 12.0f);
            h.set (ParamIDs::kTruePeak, 0.0f);
            h.prepare();
            auto out = h.run (makeIspSignal (2, 48000.0, 48000));
            float peak = std::max (out.getMagnitude (0, 0, out.getNumSamples()),
                                   out.getMagnitude (1, 0, out.getNumSamples()));
            expectLessOrEqual ((double) toDb (peak), -0.5 + 1e-4);
        }
    }
};

class TruePeakDetectorTest : public juce::UnitTest
{
public:
    TruePeakDetectorTest() : juce::UnitTest ("True-peak detector (BS.1770-4)", "AdvancedLimiter") {}

    void runTest() override
    {
        beginTest ("fs/4 sine at 45 degrees reads +3.0 dBTP");
        {
            TruePeakDetector d;
            d.prepare (48000.0);
            float peak = 0.0f;
            for (int i = 0; i < 4800; ++i)
                peak = std::max (peak, d.processSample ((float) (std::sqrt (2.0) * std::sin (kPi * 0.5 * i + kPi * 0.25)) * 0.5f));
            // samples are +-0.5 (-6.02 dBFS), true peak is 0.7071 (-3.01 dBTP)
            expectWithinAbsoluteError ((double) toDb (peak), -3.01, 0.15);
        }

        beginTest ("DC / low-frequency sine reads its sample peak (unity passband)");
        {
            TruePeakDetector d;
            d.prepare (48000.0);
            float peak = 0.0f;
            for (int i = 0; i < 48000; ++i)
                peak = std::max (peak, d.processSample ((float) (0.5 * std::sin (2.0 * kPi * 997.0 * i / 48000.0))));
            expectWithinAbsoluteError ((double) toDb (peak), toDb (0.5), 0.05);
        }
    }
};

/** At 1x the style clipper's distortion is band-limited (LimiterCore). */
class ClipBandLimitTest : public juce::UnitTest
{
public:
    ClipBandLimitTest() : juce::UnitTest ("Style clip at 1x is band-limited", "AdvancedLimiter") {}

    /** Fraction of the energy above `fromFs` (fraction of fs), Hann-windowed FFT average. */
    static double bandEnergyFraction (const float* x, int n, double fromFs)
    {
        constexpr int order = 12, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> buf (2 * size);
        double total = 0.0, band = 0.0;
        for (int start = 0; start + size <= n; start += size / 2)
        {
            for (int i = 0; i < size; ++i)
                buf[(size_t) i] = x[start + i] * (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / size));
            std::fill (buf.begin() + size, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data());
            for (int k = 1; k <= size / 2; ++k)
            {
                const double e = (double) buf[(size_t) k] * buf[(size_t) k];
                total += e;
                if ((double) k / size >= fromFs)
                    band += e;
            }
        }
        return band / std::max (total, 1e-30);
    }

    void runTest() override
    {
        for (int style = 0; style < 8; ++style)
        {
            if (getStyleBehavior ((LimiterStyle) style).clipAmount <= 0.0f)
                continue;

            beginTest ("style " + juce::String (style) + ": no clip energy above 0.46 fs at 1x");
            // 3.1 kHz sine driven 8 dB into the ceiling, sample-peak mode so only
            // the core (and its clipper) shapes the waveform
            Harness h (44100.0, 512);
            h.set (ParamIDs::kOutputLevel, -1.0f);
            h.set (ParamIDs::kInputGain, 8.0f);
            h.set (ParamIDs::kTruePeak, 0.0f);
            h.set (ParamIDs::kLimiterStyle, (float) style);
            h.set (ParamIDs::kOversample, 0.0f);
            h.prepare();
            const int n = 44100;
            auto out = h.run (makeSine (44100.0, 3100.0, 0.9, n));
            const double frac = bandEnergyFraction (out.getReadPointer (0) + 4410, n - 4410, 0.46);
            logMessage ("   energy above 0.46 fs: " + juce::String (10.0 * std::log10 (frac + 1e-30), 1) + " dB");
            expectLessOrEqual (10.0 * std::log10 (frac + 1e-30), -60.0);
        }
    }
};

static TruePeakCeilingTest truePeakCeilingTest;
static ClipBandLimitTest clipBandLimitTest;
static TruePeakDetectorTest truePeakDetectorTest;
