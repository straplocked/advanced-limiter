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
    /** A different, loud signal on every channel (sample peaks <= 0 dBFS). */
    juce::AudioBuffer<float> surroundProgramme (double sr, int channels, int n)
    {
        juce::AudioBuffer<float> b (channels, n);
        for (int ch = 0; ch < channels; ++ch)
        {
            const double f = 60.0 * (ch + 1) + 17.0;
            for (int i = 0; i < n; ++i)
            {
                double v = 0.0;
                switch (ch % 4)
                {
                    case 0:  v = std::sqrt (2.0) * std::sin (kPi * 0.5 * i + kPi * 0.25); break;   // fs/4 ISP sine, +3 dBTP
                    case 1:  v = 0.7 * std::sin (2.0 * kPi * f * i / sr) + 0.3 * std::sin (2.0 * kPi * 3100.0 * i / sr); break;
                    case 2:  v = std::sin (2.0 * kPi * f * i / sr); break;
                    default:
                    {
                        // Hann-windowed 2.5 kHz bursts (transients, but band-limited
                        // like real programme material) over a quiet tone
                        const int k = i % 4800;
                        const double w = k < 240 ? 0.5 - 0.5 * std::cos (2.0 * kPi * k / 240.0) : 0.0;
                        v = w * std::sin (2.0 * kPi * 2500.0 * i / sr + 0.37 * (i / 4800)) + 0.1 * std::sin (2.0 * kPi * f * i / sr);
                        break;
                    }
                }
                b.setSample (ch, i, (float) std::clamp (v, -1.0, 1.0));
            }
        }
        return b;
    }

    float integratedLufsAfter (Harness& h, const juce::AudioBuffer<float>& in)
    {
        h.run (in);
        auto& md = h.proc->getLimiterEngine().getMeterData();
        md.swapAndCache();
        return md.getLatestFrame().integratedLUFS;
    }
}

class SurroundTest : public juce::UnitTest
{
public:
    SurroundTest() : juce::UnitTest ("Surround layouts (5.1 / 7.1 / 7.1.2)", "AdvancedLimiter") {}

    void runTest() override
    {
        beginTest ("Supported layouts");
        {
            AdvancedLimiterProcessor p;
            auto layoutWith = [&] (const juce::AudioChannelSet& in, const juce::AudioChannelSet& out)
            {
                auto l = p.getBusesLayout();
                l.inputBuses.getReference (0) = in;
                l.outputBuses.getReference (0) = out;
                return l;
            };
            using S = juce::AudioChannelSet;
            for (auto set : { S::mono(), S::stereo(), S::createLCR(), S::quadraphonic(), S::create5point0(),
                              S::create5point1(), S::create7point0(), S::create7point1(), S::create7point1point2() })
                expect (p.checkBusesLayoutSupported (layoutWith (set, set)), set.getDescription());
            expect (! p.checkBusesLayoutSupported (layoutWith (S::create5point1(), S::stereo())), "in != out");
            for (auto set : { S::create5point1point4(), S::create7point1point4(), S::create7point1point6(), S::create9point1point6() })
                expect (p.checkBusesLayoutSupported (layoutWith (set, set)), set.getDescription());
            expect (! p.checkBusesLayoutSupported (layoutWith (S::ambisonic (1), S::ambisonic (1))), "ambisonics");
            auto keyed = layoutWith (S::create5point1(), S::create5point1());
            keyed.inputBuses.getReference (1) = S::create5point1();
            expect (p.checkBusesLayoutSupported (keyed), "5.1 with a 5.1 sidechain");
        }

        for (int channels : { 6, 8, 10, 16 })
        {
            const juce::String name = channels == 6 ? "5.1" : channels == 8 ? "7.1" : channels == 10 ? "7.1.2" : "9.1.6";

            for (int os : { 0, 2 })
            {
                beginTest (name + ": true-peak ceiling on every channel, os " + juce::String (os));
                const double sr = 48000.0;
                Harness h (sr, 512, channels);
                h.set (ParamIDs::kOutputLevel, -1.0f);
                h.set (ParamIDs::kInputGain, 6.0f);
                h.set (ParamIDs::kTruePeak, 1.0f);
                h.set (ParamIDs::kOversample, (float) os);
                h.prepare();
                expectEquals (h.proc->getTotalNumOutputChannels(), channels);

                const int n = (int) (sr * 0.5);
                auto out = h.run (surroundProgramme (sr, channels, n));
                double worst = -200.0;
                for (int ch = 0; ch < channels; ++ch)
                    worst = std::max (worst, toDb (referenceTruePeak (out.getReadPointer (ch), n, (int) (sr * 0.05))));
                logMessage ("   worst channel true peak " + juce::String (worst, 3) + " dBTP");
                expectLessOrEqual (worst, -1.0 + 0.03);
            }

            beginTest (name + ": latency matches stereo, transparent below the ceiling");
            {
                const double sr = 44100.0;
                Harness stereo (sr, 256);
                stereo.prepare();
                Harness h (sr, 256, channels);
                h.prepare();
                expectEquals (h.proc->getLatencySamples(), stereo.proc->getLatencySamples());

                const int n = 8192;
                juce::AudioBuffer<float> in (channels, n);
                for (int ch = 0; ch < channels; ++ch)
                    for (int i = 0; i < n; ++i)
                        in.setSample (ch, i, (float) (0.1 * std::sin (2.0 * kPi * (200.0 + 50.0 * ch) * i / sr)));
                auto out = h.run (in);
                const int lat = h.proc->getLatencySamples();
                double maxErr = 0.0;
                for (int ch = 0; ch < channels; ++ch)
                    for (int i = lat + 2048; i < n; ++i)   // after the input-gain smoother settles
                        maxErr = std::max (maxErr, (double) std::abs (out.getSample (ch, i) - in.getSample (ch, i - lat)));
                expectLessOrEqual (toDb (maxErr), -120.0, "not transparent / not latency-aligned");
            }

            beginTest (name + ": linked detection (a peak on one channel ducks all of them)");
            {
                const double sr = 48000.0;
                const int n = (int) (sr * 0.5);
                juce::AudioBuffer<float> in (channels, n);
                in.clear();
                const int loudCh = 2;   // centre
                for (int i = 0; i < n; ++i)
                {
                    in.setSample (0, i, (float) (0.1 * std::sin (2.0 * kPi * 440.0 * i / sr)));           // quiet L
                    in.setSample (loudCh, i, (float) (0.99 * std::sin (2.0 * kPi * 300.0 * i / sr)));     // loud C
                }

                auto levelOfL = [&] (float linkPercent)
                {
                    Harness h (sr, 512, channels);
                    h.set (ParamIDs::kOutputLevel, -6.0f);
                    h.set (ParamIDs::kTransientLink, linkPercent);
                    h.set (ParamIDs::kReleaseLink, linkPercent);
                    h.prepare();
                    auto out = h.run (in);
                    return toDb (out.getMagnitude (0, n / 2, n / 2));
                };
                const double linked = levelOfL (100.0f);
                const double unlinked = levelOfL (0.0f);
                logMessage ("   quiet L channel: linked " + juce::String (linked, 2) + " dB, unlinked " + juce::String (unlinked, 2) + " dB");
                expectLessOrEqual (linked, toDb (0.1) - 4.0, "L was not ducked with the centre");
                expectWithinAbsoluteError (unlinked, toDb (0.1), 0.2, "unlinked L should not be ducked (final stage aside)");
            }
        }

        beginTest ("5.1 loudness: BS.1770 channel weights, LFE excluded");
        {
            const double sr = 48000.0;
            const int n = (int) (sr * 6.0);
            auto measure = [&] (std::initializer_list<int> activeChannels)
            {
                juce::AudioBuffer<float> in (6, n);
                in.clear();
                const double amp = std::pow (10.0, -23.0 / 20.0);
                for (int ch : activeChannels)
                    for (int i = 0; i < n; ++i)
                        in.setSample (ch, i, (float) (amp * std::sin (2.0 * kPi * 1000.0 * i / sr)));
                Harness h (sr, 512, 6);
                h.prepare();
                return integratedLufsAfter (h, in);
            };
            // 5.1 = L R C LFE Ls Rs. A -23 dBFS 1 kHz sine on L+R reads -23 LUFS
            // (EBU Tech 3341 case 1); on Ls+Rs it is weighted +1.5 dB; on the
            // LFE it is not measured at all.
            const float lr = measure ({ 0, 1 });
            const float surrounds = measure ({ 4, 5 });
            const float lfe = measure ({ 3 });
            logMessage ("   L+R " + juce::String (lr, 2) + ", Ls+Rs " + juce::String (surrounds, 2) + ", LFE " + juce::String (lfe, 1));
            expectWithinAbsoluteError (lr, -23.0f, 0.1f);
            expectWithinAbsoluteError (surrounds, -23.0f + 1.49f, 0.1f);
            expectLessOrEqual (lfe, -70.0f);
        }

        beginTest ("Mono loudness is still dual mono");
        {
            const double sr = 48000.0;
            Harness h (sr, 512, 1);
            h.prepare();
            const float lufs = integratedLufsAfter (h, makeSine (sr, 1000.0, std::pow (10.0, -23.0 / 20.0), (int) (sr * 6.0), 1));
            expectWithinAbsoluteError (lufs, -23.0f, 0.1f);
        }

        beginTest ("7.1: delta nulls when idle, bypass is latency-aligned");
        {
            const double sr = 48000.0;
            const int n = 16384;
            juce::AudioBuffer<float> in (8, n);
            for (int ch = 0; ch < 8; ++ch)
                for (int i = 0; i < n; ++i)
                    in.setSample (ch, i, (float) (0.05 * std::sin (2.0 * kPi * (100.0 + 30.0 * ch) * i / sr)));

            Harness d (sr, 512, 8);
            d.set (ParamIDs::kDelta, 1.0f);
            d.prepare();
            auto outD = d.run (in);
            float worst = 0.0f;
            for (int ch = 0; ch < 8; ++ch)
                worst = std::max (worst, outD.getMagnitude (ch, n / 2, n / 2));
            expectLessOrEqual (toDb (worst), -120.0, "delta does not null");

            Harness b (sr, 512, 8);
            b.set (ParamIDs::kBypass, 1.0f);
            b.prepare();
            auto outB = b.run (in);
            const int lat = b.proc->getLatencySamples();
            double err = 0.0;
            for (int ch = 0; ch < 8; ++ch)
                for (int i = n / 2; i < n; ++i)
                    err = std::max (err, (double) std::abs (outB.getSample (ch, i) - in.getSample (ch, i - lat)));
            expectLessOrEqual (toDb (err), -120.0, "bypass not aligned");
        }
    }
};

static SurroundTest surroundTest;
