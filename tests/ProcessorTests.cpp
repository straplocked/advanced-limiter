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
    bool allFinite (const juce::AudioBuffer<float>& b)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (ch, i)) || std::abs (b.getSample (ch, i)) > 1.0e6f)
                    return false;
        return true;
    }

    /** Largest |second difference| — a click shows up as a spike here. */
    double maxSecondDiff (const juce::AudioBuffer<float>& b, int from)
    {
        double m = 0.0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            const float* x = b.getReadPointer (ch);
            for (int i = std::max (from, 2); i < b.getNumSamples(); ++i)
                m = std::max (m, (double) std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
        }
        return m;
    }
}

class ProcessorTest : public juce::UnitTest
{
public:
    ProcessorTest() : juce::UnitTest ("Processor robustness / state / smoothing", "AdvancedLimiter") {}

    void runTest() override
    {
        beginTest ("No limiting below the ceiling: default settings are bit-transparent (delayed)");
        {
            Harness h (48000.0, 512);
            h.prepare();
            auto in = makeSine (48000.0, 1000.0, 0.5, 48000); // -6 dBFS, ceiling -0.3
            auto out = h.run (in);
            const int lat = h.proc->getLatencySamples();
            double maxErr = 0.0;
            for (int i = 4800; i < 48000; ++i)
                maxErr = std::max (maxErr, (double) std::abs (out.getSample (0, i) - in.getSample (0, i - lat)));
            logMessage ("   max deviation " + juce::String (toDb (maxErr), 1) + " dBFS");
            expectLessOrEqual (toDb (maxErr), -120.0, "signal under the ceiling is coloured");
        }

        beginTest ("Every style is transparent 6 dB under the ceiling");
        for (int style = 0; style < 8; ++style)
        {
            Harness h (48000.0, 512);
            h.set (ParamIDs::kLimiterStyle, (float) style);
            h.prepare();
            auto in = makeSine (48000.0, 1000.0, 0.48, 24000);
            auto out = h.run (in);
            const int lat = h.proc->getLatencySamples();
            double maxErr = 0.0;
            for (int i = 4800; i < 24000; ++i)
                maxErr = std::max (maxErr, (double) std::abs (out.getSample (0, i) - in.getSample (0, i - lat)));
            logMessage ("   style " + juce::String (style) + ": max deviation " + juce::String (toDb (maxErr), 1) + " dBFS");
            expectLessOrEqual (toDb (maxErr), -100.0);
        }

        beginTest ("State round trip restores every parameter");
        {
            Harness a;
            juce::Random rng (7);
            for (auto* p : a.proc->getParameters())
                p->setValueNotifyingHost (rng.nextFloat());
            juce::MemoryBlock mb;
            a.proc->getStateInformation (mb);

            Harness b;
            b.proc->setStateInformation (mb.getData(), (int) mb.getSize());
            auto pa = a.proc->getParameters();
            auto pb = b.proc->getParameters();
            expectEquals (pa.size(), pb.size());
            for (int i = 0; i < pa.size(); ++i)
                expectEquals (pb[i]->getCurrentValueAsText(), pa[i]->getCurrentValueAsText(),
                              pa[i]->getName (64) + " not restored");
        }

        beginTest ("Loading a user preset keeps the monitoring state (bypass/delta/audition)");
        {
            Harness h;
            auto& pm = h.proc->getPresetManager();
            h.set (ParamIDs::kBypass, 1.0f);
            h.set (ParamIDs::kDelta, 1.0f);
            h.set (ParamIDs::kOutputLevel, -3.0f);
            const juce::String presetName = "zz_overnight_test_preset_" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 20));
            expect (pm.saveCurrentAsPreset (presetName));
            const int idx = pm.getCurrentPresetIndex();
            h.set (ParamIDs::kBypass, 0.0f);
            h.set (ParamIDs::kDelta, 0.0f);
            h.set (ParamIDs::kOutputLevel, -1.0f);
            pm.applyPreset (idx);
            expectWithinAbsoluteError (h.get (ParamIDs::kOutputLevel), -3.0f, 0.01f, "preset not applied");
            expectEquals (h.get (ParamIDs::kBypass), 0.0f, "preset load bypassed the plugin");
            expectEquals (h.get (ParamIDs::kDelta), 0.0f, "preset load enabled delta");
            pm.deleteUserPreset (pm.getCurrentPresetIndex());
        }

        beginTest ("Robust to block sizes larger than prepared, 1-sample blocks, rate changes");
        {
            Harness h (44100.0, 256);
            h.set (ParamIDs::kOversample, 2.0f);
            h.set (ParamIDs::kInputGain, 12.0f);
            h.prepare();
            auto in = makeSine (44100.0, 3000.0, 0.9, 8192);
            expect (allFinite (h.run (in, 1)));
            expect (allFinite (h.run (in, 2048)));  // > prepared block size
            h.sampleRate = 192000.0; h.blockSize = 64;
            h.prepare();
            expect (allFinite (h.run (in, 4096)));
        }

        beginTest ("Robust to absurd input levels");
        {
            Harness h (48000.0, 512);
            h.prepare();
            auto in = makeSine (48000.0, 100.0, 1.0e6, 9600);
            auto out = h.run (in);
            expect (allFinite (out));
            expectLessOrEqual ((double) out.getMagnitude (0, 0, 9600), 1.0);
        }

        beginTest ("NaN / Inf input does not poison the processor");
        {
            Harness h (48000.0, 256);
            h.set (ParamIDs::kOversample, 1.0f);
            h.prepare();
            auto bad = makeSine (48000.0, 1000.0, 0.5, 1024);
            bad.setSample (0, 100, std::numeric_limits<float>::quiet_NaN());
            bad.setSample (1, 200, std::numeric_limits<float>::infinity());
            bad.setSample (0, 300, -std::numeric_limits<float>::infinity());
            h.run (bad);
            auto out = h.run (makeSine (48000.0, 1000.0, 0.5, 9600));
            expect (allFinite (out), "non-finite output after a NaN/Inf input sample");
        }

        beginTest ("MIDI CC mapped to a parameter drives it from the audio thread");
        {
            Harness h (48000.0, 256);
            h.prepare();
            h.proc->getMIDILearnManager().assignCC (20, ParamIDs::kRelease);
            juce::AudioBuffer<float> buf (2, 256);
            buf.clear();
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (1, 20, 127), 0);
            h.proc->processBlock (buf, midi);
            expectWithinAbsoluteError (h.proc->getAPVTS().getParameter (ParamIDs::kRelease)->getValue(), 1.0f, 1e-6f);
        }

        beginTest ("External sidechain drives the gain reduction");
        {
            auto runWithKey = [] (bool scOn)
            {
                Harness h (48000.0, 256);
                auto layout = h.proc->getBusesLayout();
                layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
                h.proc->setBusesLayout (layout);
                h.set (ParamIDs::kSCExternal, scOn ? 1.0f : 0.0f);
                h.prepare();
                // main: quiet sine (no GR on its own); key: loud bursts
                auto main = makeSine (48000.0, 500.0, 0.1, 48000);
                juce::AudioBuffer<float> in (4, 48000);
                in.clear();
                for (int ch = 0; ch < 2; ++ch)
                    in.copyFrom (ch, 0, main, ch, 0, 48000);
                for (int i = 24000; i < 36000; ++i)
                    for (int ch = 2; ch < 4; ++ch)
                        in.setSample (ch, i, (i % 48) < 24 ? 3.0f : -3.0f);
                auto out = h.run (in);
                return std::make_pair (out.getMagnitude (0, 4800, 9600), out.getMagnitude (0, 30000, 4000));
            };
            auto [offBefore, offDuring] = runWithKey (false);
            auto [onBefore, onDuring] = runWithKey (true);
            expectWithinAbsoluteError (offDuring, offBefore, 1e-3f, "key must not act when SC External is off");
            expectWithinAbsoluteError (onBefore, offBefore, 1e-3f);
            logMessage ("   key burst: " + juce::String (toDb (onDuring / onBefore), 1) + " dB of gain reduction");
            expectLessThan (toDb (onDuring / onBefore), -6.0, "key did not reduce the gain");
        }

        beginTest ("Mono layout processes");
        {
            Harness h (48000.0, 512, 1);
            h.set (ParamIDs::kInputGain, 10.0f);
            h.prepare();
            juce::AudioBuffer<float> in (1, 9600);
            auto st = makeSine (48000.0, 200.0, 0.9, 9600);
            in.copyFrom (0, 0, st, 0, 0, 9600);
            auto out = h.run (in);
            expect (allFinite (out));
            expectLessOrEqual ((double) out.getMagnitude (0, 0, 9600), (double) std::pow (10.0f, -0.3f / 20.0f) + 1e-6);
        }

        // Click test: a steady -20 dBFS 1 kHz sine with ~6 dB of limiting,
        // then a parameter jumps mid-stream. A smooth change keeps the second
        // difference close to the clean signal's (~0.017 * amplitude).
        struct Change { const char* id; float from; float to; };
        const Change changes[] = {
            { ParamIDs::kInputGain,    20.0f, 26.0f },
            { ParamIDs::kOutputLevel,  -0.3f, -6.0f },
            { ParamIDs::kOutputLevel,  -6.0f, -0.3f },
            { ParamIDs::kLimiterStyle,  0.0f,  5.0f },
            { ParamIDs::kRelease,     100.0f, 10.0f },
            { ParamIDs::kTruePeak,      1.0f,  0.0f },
            { ParamIDs::kChannelMode,   0.0f,  1.0f },
            { ParamIDs::kUnityGain,     0.0f,  1.0f },
            { ParamIDs::kBypass,        0.0f,  1.0f },
            { ParamIDs::kBypass,        1.0f,  0.0f },
            { ParamIDs::kDelta,         0.0f,  1.0f },
            { ParamIDs::kAudition,      0.0f,  1.0f },
            { ParamIDs::kLookahead,     2.0f,  4.0f },   // latency change: faded
            { ParamIDs::kOversample,    0.0f,  2.0f },   // latency change: faded
        };
        for (auto c : changes)
        {
            beginTest (juce::String ("No click when ") + c.id + " changes " + juce::String (c.from) + " -> " + juce::String (c.to));
            Harness h (48000.0, 256);
            h.set (ParamIDs::kInputGain, 20.0f);
            h.set (c.id, c.from);
            h.prepare();
            auto in = makeSine (48000.0, 1000.0, 0.1, 48000, 2, 0.0);
            // L/R slightly different so M/S switching is meaningful
            in.applyGain (1, 0, 48000, 0.7f);
            auto out1 = h.run (in);
            h.set (c.id, c.to);
            auto out2 = h.run (in);
            juce::AudioBuffer<float> joined (2, 96000);
            for (int ch = 0; ch < 2; ++ch)
            {
                joined.copyFrom (ch, 0, out1, ch, 0, 48000);
                joined.copyFrom (ch, 48000, out2, ch, 0, 48000);
            }
            const double steady = maxSecondDiff (out1, 24000) / std::max (1e-9f, out1.getMagnitude (0, 24000, 24000));
            const double peakNorm = std::max (1e-9f, std::max (out1.getMagnitude (0, 24000, 24000), out2.getMagnitude (0, 24000, 24000)));
            const double around = maxSecondDiff (joined, 47000) / peakNorm;
            logMessage ("   normalised 2nd diff: steady " + juce::String (steady, 4) + ", around change " + juce::String (around, 4));
            // Switching L/R <-> M/S changes how much gain reduction the programme
            // needs; the new GR is reached at attack speed like any transient, so
            // allow a little more there (no waveform discontinuity).
            const double limit = juce::String (c.id) == ParamIDs::kChannelMode ? 0.15 : 0.06;
            expectLessOrEqual (around, std::max (limit, steady * 2.0), "click on parameter change");
        }
    }
};

static ProcessorTest processorTest;
