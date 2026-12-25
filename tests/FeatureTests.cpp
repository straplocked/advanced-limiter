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

// Surround linking, meters and loudness controls, display history, presets,
// sessions and the editor.

#include "TestHelpers.h"
#include "PluginEditor.h"
#include "metering/MeterScales.h"

using namespace TestHelpers;

namespace
{
    constexpr double kRate = 48000.0;

    struct FakePlayHead : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return info; }
        PositionInfo info;
    };

    LimiterMeterFrame latestFrame (Harness& h)
    {
        auto& data = h.proc->getLimiterEngine().getMeterData();
        data.swapAndCache();
        return data.getLatestFrame();
    }

    juce::AudioBuffer<float> makeTones (int channels, int length, double level, std::initializer_list<int> loudChannels, double loudLevel)
    {
        juce::AudioBuffer<float> b (channels, length);
        for (int ch = 0; ch < channels; ++ch)
        {
            const bool loud = std::find (loudChannels.begin(), loudChannels.end(), ch) != loudChannels.end();
            for (int i = 0; i < length; ++i)
                b.setSample (ch, i, (float) ((loud ? loudLevel : level) * std::sin (2.0 * kPi * (loud ? 100.0 : 1000.0) * i / kRate)));
        }
        return b;
    }

    ScrollingHistoryPoint reductionPoint (float dB)
    {
        ScrollingHistoryPoint p;
        p.gainReduction = dB;
        return p;
    }
}

class FeatureTest : public juce::UnitTest
{
public:
    FeatureTest() : juce::UnitTest ("Features", "AdvancedLimiter") {}

    void runTest() override
    {
        surroundLinking();
        loudnessControls();
        levelMeters();
        history();
        scales();
        presetsAndSessions();
        editor();
    }

private:
    void surroundLinking()
    {
        // 5.1 in JUCE's order: L R C LFE Ls Rs
        beginTest ("Every surround channel with a partner is in its group");
        for (int channels : { 6, 8, 10, 12, 16 })
        {
            const auto layout = ChannelConfig::defaultLayout (channels);
            const auto apart = ChannelConfig::linkGroups (layout, false), withCentre = ChannelConfig::linkGroups (layout, true);
            int alone = 0;
            for (int ch = 0; ch < channels; ++ch)
                alone += std::count (apart.group.begin(), apart.group.begin() + channels, apart.group[(size_t) ch]) == 1 ? 1 : 0;
            expectEquals (alone, 2, layout.getDescription() + ": only C and LFE have no partner");
            const auto centre = (size_t) layout.getChannelIndexForType (juce::AudioChannelSet::centre);
            const auto left = (size_t) layout.getChannelIndexForType (juce::AudioChannelSet::left);
            expect (apart.group[centre] != apart.group[left]);
            expect (withCentre.group[centre] == withCentre.group[left]);
        }

        // How far a loud channel pulls the others down, by the core alone
        // (12 dB over a ceiling of -12, quiet tones 20 dB below it).
        auto ducking = [] (int loudChannel, float all, bool centre, bool lfe)
        {
            const auto groups = ChannelConfig::linkGroups (ChannelConfig::defaultLayout (6), centre);
            LimiterCore core;
            core.prepare (kRate, 512);
            core.updateParameters (96, 0.1f, 100.0f, 100.0f, 100.0f, -12.0f, LimiterStyle::Transparent);
            core.setSurroundLink (groups, all, all, lfe);
            const int length = 24000;
            auto b = makeTones (6, length, 0.025, { loudChannel }, 1.0);
            float l = 0.0f, r = 0.0f;
            for (int start = 0; start < length; start += 512)
            {
                std::array<float*, 6> channels {};
                for (int ch = 0; ch < 6; ++ch)
                    channels[(size_t) ch] = b.getWritePointer (ch, start);
                core.process (channels.data(), 6, juce::jmin (512, length - start), l, r);
            }
            std::array<double, 6> result {};
            for (int ch = 0; ch < 6; ++ch)
                result[(size_t) ch] = toDb (b.getMagnitude (ch, length / 2, length / 2) / 0.025);
            return result;
        };

        beginTest ("Linking all channels moves all of them");
        {
            const auto d = ducking (0, 100.0f, false, true);
            for (int ch : { 1, 2, 3, 4, 5 })
                expectLessThan (d[(size_t) ch], -8.0);
        }
        beginTest ("Linking pairs moves the partner only");
        {
            const auto d = ducking (0, 0.0f, false, true);
            expectLessThan (d[1], -8.0);
            for (int ch : { 2, 3, 4, 5 })
                expectWithinAbsoluteError (d[(size_t) ch], 0.0, 0.05);
        }
        beginTest ("The centre joins its pair on request");
        {
            const auto d = ducking (2, 0.0f, true, true);
            expectLessThan (d[0], -8.0);
            expectLessThan (d[1], -8.0);
            expectWithinAbsoluteError (d[4], 0.0, 0.05);
        }
        beginTest ("Without the LFE linked, a loud LFE leaves the others alone, and the other way round");
        {
            auto d = ducking (3, 100.0f, false, false);
            for (int ch : { 0, 1, 2, 4, 5 })
                expectWithinAbsoluteError (d[(size_t) ch], 0.0, 0.05);
            d = ducking (0, 100.0f, false, false);
            expectWithinAbsoluteError (d[3], 0.0, 0.05);
            expectLessThan (d[5], -8.0);
        }
        beginTest ("Halfway between pairs and all is halfway");
        {
            const auto d = ducking (0, 50.0f, false, true), full = ducking (0, 100.0f, false, true);
            expect (d[4] < -2.0 && d[4] > full[4] + 1.0, juce::String (d[4]));
        }
    }

    void loudnessControls()
    {
        beginTest ("Hold stops the loudness measurement, and the highest values stay until the reset");
        {
            Harness h (kRate, 480);
            h.prepare();
            auto& data = h.proc->getLimiterEngine().getMeterData();
            h.run (makeSine (kRate, 1000.0, 0.1, (int) kRate * 4));
            const auto before = latestFrame (h);
            expectWithinAbsoluteError (before.shortTermMax, -20.0f, 0.2f);

            data.setLoudnessPaused (true);
            h.run (makeSine (kRate, 1000.0, 0.5, (int) kRate * 4));
            expectEquals (latestFrame (h).integratedLUFS, before.integratedLUFS);
            data.setLoudnessPaused (false);
            h.run (makeSine (kRate, 1000.0, 0.5, (int) kRate));
            h.run (makeSine (kRate, 1000.0, 0.05, (int) kRate));
            const auto after = latestFrame (h);
            expectWithinAbsoluteError (after.momentaryMax, -6.0f, 0.2f);
            expectLessThan (after.momentaryLUFS, -20.0f);

            data.resetLoudness();
            h.run (makeSine (kRate, 1000.0, 0.05, (int) kRate));
            expectWithinAbsoluteError (latestFrame (h).momentaryMax, -26.0f, 0.3f);
        }

        beginTest ("The measurement restarts when playback starts, if asked to");
        for (bool enabled : { false, true })
        {
            Harness h (kRate, 480);
            h.set (ParamIDs::kLoudnessAutoReset, enabled ? 1.0f : 0.0f);
            h.prepare();
            FakePlayHead transport;
            h.proc->setPlayHead (&transport);
            h.run (makeSine (kRate, 1000.0, 0.5, (int) kRate * 2));
            transport.info.setIsPlaying (true);
            h.run (makeSine (kRate, 1000.0, 0.05, (int) kRate * 2));
            const float loudness = latestFrame (h).integratedLUFS;
            h.proc->setPlayHead (nullptr);
            if (enabled)
                expectWithinAbsoluteError (loudness, -26.0f, 0.3f);
            else
                expectGreaterThan (loudness, -10.0f);
        }

        beginTest ("Custom target");
        expectEquals (LoudnessTargets::lufs (LoudnessTargets::kCustom, -18.5f), -18.5f);
        expectEquals (LoudnessTargets::lufs (3, -18.5f), -14.0f);
        expectEquals (LoudnessTargets::lufs (5, -18.5f), -9.0f);
    }

    void levelMeters()
    {
        beginTest ("RMS of a sine reads its peak level; each channel has its own");
        Harness h (kRate, 512);
        h.prepare();
        auto in = makeSine (kRate, 1000.0, 0.5, (int) kRate * 2);
        in.applyGain (1, 0, in.getNumSamples(), 0.5f);
        h.run (in);
        const auto frame = latestFrame (h);
        expectEquals (frame.numChannels, 2);
        expectWithinAbsoluteError (frame.outputRms[0], -6.02f, 0.1f);
        expectWithinAbsoluteError (frame.outputRms[1], -12.04f, 0.1f);
        expectWithinAbsoluteError (frame.outputPeak[0], -6.02f, 0.1f);

        beginTest ("True peaks show between the samples, sample peaks do not");
        {
            // fs/4 at 45 degrees: samples at 0.707 of the peak
            Harness t (kRate, 512);
            t.prepare();
            t.run (makeSine (kRate, kRate / 4.0, 0.5, (int) kRate, 2, kPi / 4.0));
            const auto f = latestFrame (t);
            expectWithinAbsoluteError (f.outputPeak[0], -9.03f, 0.1f);
            expectWithinAbsoluteError (f.outputTruePeak[0], -6.02f, 0.3f);
        }

        beginTest ("The highest peaks can start again");
        h.proc->getLimiterEngine().getMeterData().resetPeaks();
        in.applyGain (0.1f);
        h.run (in);
        h.proc->getLimiterEngine().getMeterData().resetPeaks();
        h.run (in);
        expectWithinAbsoluteError (latestFrame (h).outputPeak[0], -26.02f, 0.1f);
    }

    void history()
    {
        beginTest ("No peak gets lost on its way to the display, at any buffer size");
        for (int block : { 32, 441, 4096 })
        {
            Harness h (kRate, block);
            h.set (ParamIDs::kInputGain, 0.0f);
            h.prepare();
            auto in = makeSine (kRate, 200.0, 0.01, (int) kRate * 5);
            for (int k = 1; k < 9; ++k)
                for (int i = 0; i < 24; ++i)            // eight short bursts
                    for (int ch = 0; ch < 2; ++ch)
                        in.setSample (ch, k * 24000 + i, i % 12 < 6 ? 2.0f : -2.0f);
            h.run (in);
            std::vector<ScrollingHistoryPoint> points;
            h.proc->getLimiterEngine().getMeterData().readHistory ([&] (const ScrollingHistoryPoint& p) { points.push_back (p); });
            expectWithinAbsoluteError ((int) points.size(), 500, 10);
            int bursts = 0;
            for (size_t i = 1; i < points.size(); ++i)
                bursts += points[i].inputLevel > 5.0f && points[i - 1].inputLevel <= 5.0f ? 1 : 0;
            expectEquals (bursts, 8);
        }

        beginTest ("The overview keeps the deepest reduction and its place, however long it runs");
        {
            ScrollingLevelHistory history;
            const int length = 100000;
            for (int i = 0; i < length; ++i)
                history.push (reductionPoint (i == 25000 ? -9.0f : -1.0f));
            expectLessOrEqual (history.getOverviewSize(), ScrollingLevelHistory::kOverviewSize);
            const auto columns = LimiterDisplay::makeColumns (history, LimiterDisplay::infinite, 800);
            int deepest = 0;
            for (int x = 0; x < 800; ++x)
                if (columns[(size_t) x].point.gainReduction < columns[(size_t) deepest].point.gainReduction)
                    deepest = x;
            expectEquals (columns[(size_t) deepest].point.gainReduction, -9.0f);
            expectWithinAbsoluteError (deepest, 200, 2);
            history.resetOverview();
            expectEquals (history.getOverviewSize(), 0);
        }

        beginTest ("Every display mode shows the last moment on the right, and older ones to the left");
        {
            ScrollingLevelHistory history;
            for (int i = 0; i < 13000; ++i)
                history.push (reductionPoint (i == 12999 ? -7.0f : i == 12200 ? -5.0f : i == 4000 ? -3.0f : 0.0f));
            for (int mode : { LimiterDisplay::slowDown, LimiterDisplay::fast, LimiterDisplay::slow })
            {
                const auto columns = LimiterDisplay::makeColumns (history, mode, 900);
                auto position = [&] (float reduction)
                {
                    for (int x = 0; x < 900; ++x)
                        if (columns[(size_t) x].point.gainReduction == reduction)
                            return x;
                    return -1;
                };
                expectGreaterOrEqual (position (-7.0f), 897);
                expect (position (-5.0f) >= 0 && position (-5.0f) < position (-7.0f), "8 seconds ago");
                expect ((position (-3.0f) >= 0) == (mode == LimiterDisplay::slowDown), "90 seconds ago");
            }
        }

        beginTest ("Peaks keep their shape while they scroll");
        {
            ScrollingLevelHistory history;
            juce::Random rng (3);
            for (int i = 0; i < 3000; ++i)
                history.push (reductionPoint (-rng.nextFloat()));
            auto before = LimiterDisplay::makeColumns (history, LimiterDisplay::slow, 300);
            for (int i = 0; i < 4; ++i)
                history.push (reductionPoint (0.0f));
            auto after = LimiterDisplay::makeColumns (history, LimiterDisplay::slow, 300);
            for (size_t x = 1; x + 1 < 299; ++x)
                expectEquals (after[x].point.gainReduction, before[x + 1].point.gainReduction);
        }

        beginTest ("Peak labels: the deepest first, never on top of each other");
        {
            std::vector<LimiterDisplay::Column> columns (600);
            for (auto [x, reduction] : { std::pair { 100, -4.0f }, { 120, -6.0f }, { 300, -2.0f }, { 500, -0.2f } })
                columns[(size_t) x] = { true, reductionPoint (reduction) };
            const auto labels = LimiterDisplay::findPeakLabels (columns, 64, 10);
            expect (labels == std::vector<int> { 120, 300 });
        }
    }

    void scales()
    {
        beginTest ("Every scale has a line at its 0");
        for (int i = 0; i < (int) MeterScales::kScales.size(); ++i)
        {
            bool found = false;
            for (float db = MeterScales::firstGridLine (i); db >= -MeterScales::get (i).range; db -= MeterScales::gridStep (i))
            {
                expectLessOrEqual (db, 0.0f);
                found = found || std::abs (db + MeterScales::get (i).labelOffset) < 0.001f;
            }
            expect (found, MeterScales::get (i).name);
        }
        expectEquals (MeterScales::get (5).labelOffset, 20.0f);
    }

    void presetsAndSessions()
    {
        beginTest ("A preset resets the sound and leaves meters, monitoring and export settings alone");
        {
            Harness h;
            h.set (ParamIDs::kChannelMode, 1.0f);
            h.set (ParamIDs::kDCFilter, 1.0f);
            h.set (ParamIDs::kOversample, 3.0f);
            h.set (ParamIDs::kDitherOn, 1.0f);
            h.set (ParamIDs::kLoudnessTarget, 6.0f);
            h.set (ParamIDs::kLoudnessCustom, -11.0f);
            h.proc->getPresetManager().applyPreset (0);
            expectEquals (h.get (ParamIDs::kChannelMode), 0.0f);
            expectEquals (h.get (ParamIDs::kDCFilter), 0.0f);
            expectEquals (h.get (ParamIDs::kOversample), 3.0f);
            expectEquals (h.get (ParamIDs::kDitherOn), 1.0f);
            expectEquals (h.get (ParamIDs::kLoudnessTarget), 6.0f);
            expectWithinAbsoluteError (h.get (ParamIDs::kLoudnessCustom), -11.0f, 0.01f);
        }

        beginTest ("Lock keeps gain and output through a preset, and is one undo step");
        {
            Harness h;
            h.set (ParamIDs::kInputGain, 7.0f);
            h.set (ParamIDs::kOutputLevel, -2.0f);
            h.set (ParamIDs::kRelease, 321.0f);
            h.proc->getPresetManager().setOutputLocked (true);
            h.proc->getPresetManager().applyPreset (13);
            expectWithinAbsoluteError (h.get (ParamIDs::kInputGain), 7.0f, 0.01f);
            expectWithinAbsoluteError (h.get (ParamIDs::kOutputLevel), -2.0f, 0.01f);
            expectWithinAbsoluteError (h.get (ParamIDs::kRelease), 30.0f, 0.2f);
            expect (h.proc->getUndoManager().undo());
            expectWithinAbsoluteError (h.get (ParamIDs::kRelease), 321.0f, 0.2f);
            expect (! h.proc->getUndoManager().canUndo());
        }

        beginTest ("Automation does not fill the undo history");
        {
            Harness h;
            h.prepare();
            h.set (ParamIDs::kRelease, 200.0f);
            expect (! h.proc->getUndoManager().canUndo());
        }

        beginTest ("A/B: copy goes to the other slot, and both travel with the session");
        {
            Harness h;
            h.set (ParamIDs::kInputGain, 3.0f);
            h.proc->toggleAB();                                 // B starts as a copy
            h.set (ParamIDs::kInputGain, 9.0f);
            juce::MemoryBlock session;
            h.proc->setEditorSize (1200, 800);
            h.proc->getStateInformation (session);

            Harness loaded;
            loaded.proc->setStateInformation (session.getData(), (int) session.getSize());
            expect (! loaded.proc->isStateA());
            expectWithinAbsoluteError (loaded.get (ParamIDs::kInputGain), 9.0f, 0.01f);
            expect (loaded.proc->getEditorSize() == juce::Point<int> (1200, 800));
            loaded.proc->toggleAB();
            expectWithinAbsoluteError (loaded.get (ParamIDs::kInputGain), 3.0f, 0.01f);
            loaded.proc->toggleAB();
            loaded.proc->copyToOtherSlot();
            loaded.proc->toggleAB();
            expectWithinAbsoluteError (loaded.get (ParamIDs::kInputGain), 9.0f, 0.01f);
        }

        beginTest ("A session from before this version loads with every channel linked");
        {
            Harness h;
            auto state = h.proc->getAPVTS().copyState();
            for (int i = state.getNumChildren(); --i >= 0;)
                if (juce::StringArray { ParamIDs::kTransientLinkAll, ParamIDs::kReleaseLinkAll, ParamIDs::kLinkCentre,
                                        ParamIDs::kLinkLFE, ParamIDs::kTruePeakMeter, ParamIDs::kCompactMode }
                        .contains (state.getChild (i).getProperty ("id").toString()))
                    state.removeChild (i, nullptr);
            juce::MemoryBlock session;
            juce::AudioProcessor::copyXmlToBinary (*state.createXml(), session);
            h.set (ParamIDs::kTransientLinkAll, 0.0f);
            h.set (ParamIDs::kLinkLFE, 0.0f);
            h.proc->setStateInformation (session.getData(), (int) session.getSize());
            expectEquals (h.get (ParamIDs::kTransientLinkAll), 100.0f);
            expectEquals (h.get (ParamIDs::kLinkLFE), 1.0f);
        }
    }

    void editor()
    {
        beginTest ("Mini view and back keeps the window size");
        Harness h;
        h.prepare();
        h.proc->setEditorSize (1100, 700);
        std::unique_ptr<juce::AudioProcessorEditor> window (h.proc->createEditor());
        auto& ed = dynamic_cast<AdvancedLimiterEditor&> (*window);
        expect (ed.getBounds().getWidth() == 1100 && ed.getHeight() == 700);
        ed.setCompact (true);
        expectLessThan (ed.getHeight(), 300);
        ed.setCompact (false);
        expectEquals (ed.getHeight(), 700);

        beginTest ("Alt-drag on Output moves Input Gain the other way");
        {
            auto& knob = ed.getControlStrip().getOutputControl();
            const auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            auto event = [&] (float y, bool dragged)
            {
                return juce::MouseEvent (source, { 20.0f, y }, juce::ModifierKeys (juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier),
                                         juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &knob, &knob, now, { 20.0f, 20.0f }, now, 1, dragged);
            };
            knob.mouseDown (event (20.0f, false));
            knob.mouseDrag (event (60.0f, true));
            knob.mouseUp (event (60.0f, true));
            const float moved = h.get (ParamIDs::kOutputLevel) - (-0.3f);
            expectLessThan (moved, -1.0f);
            expectWithinAbsoluteError (h.get (ParamIDs::kInputGain), -moved, 0.05f);
        }

        beginTest ("Every meter scale and display mode paints, in stereo and in 9.1.6");
        for (int channels : { 2, 16 })
        {
            Harness s (kRate, 512, channels);
            s.set (ParamIDs::kInputGain, 12.0f);
            s.set (ParamIDs::kLoudnessTarget, 3.0f);
            s.prepare();
            std::unique_ptr<juce::AudioProcessorEditor> w (s.proc->createEditor());
            auto& e = dynamic_cast<AdvancedLimiterEditor&> (*w);
            s.run (makeTones (channels, 48000, 0.2, { 0 }, 0.9));
            for (int i = 0; i < 7; ++i)
            {
                s.set (ParamIDs::kMeterScale, (float) i);
                s.set (ParamIDs::kDisplayMode, (float) (i % 5));
                e.timerCallback();
                e.createComponentSnapshot (e.getLocalBounds());
            }
            expect (e.getControlStrip().isSurround() == (channels > 2));
        }
    }
};

static FeatureTest featureTest;
