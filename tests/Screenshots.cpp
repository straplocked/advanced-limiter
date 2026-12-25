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

// Opt-in documentation renders: `AdvancedLimiterTests screenshots [outDir]`
// (run under xvfb-run on a headless machine). Drives the real processor with
// a synthetic beat, then paints the real editor into PNGs:
//   <outDir>/editor.png            one still at a loudness target
//   <outDir>/frames/frame_NNN.png  a sequence while the input gain rises,
//                                  for tools/make_gif.sh to stitch into a GIF.

#include "TestHelpers.h"
#include "PluginEditor.h"
#include "metering/LoudnessTargets.h"
#include "utils/Constants.h"

using namespace TestHelpers;

namespace
{
    /** Kick, snare, bass and a pad: enough crest factor to see the limiter work. */
    struct Beat
    {
        double sr;
        long long pos = 0;
        juce::Random rng { 7 };

        void render (juce::AudioBuffer<float>& b)
        {
            const double bar = 2.0;                       // 120 bpm, 4/4
            for (int i = 0; i < b.getNumSamples(); ++i, ++pos)
            {
                const double t = pos / sr;
                const double beatT = std::fmod (t, bar / 4.0);
                const double kickEnv = std::exp (-beatT * 18.0);
                const double kick = 0.9 * kickEnv * std::sin (2.0 * kPi * (48.0 + 90.0 * std::exp (-beatT * 40.0)) * beatT);
                const double snareT = std::fmod (t + bar / 4.0, bar / 2.0);
                const double snare = 0.45 * std::exp (-snareT * 25.0) * (rng.nextFloat() * 2.0 - 1.0);
                const double bass = 0.25 * std::sin (2.0 * kPi * 55.0 * t) * (0.6 + 0.4 * std::sin (2.0 * kPi * 0.5 * t));
                const double pad = 0.06 * (std::sin (2.0 * kPi * 220.0 * t) + std::sin (2.0 * kPi * 277.2 * t) + std::sin (2.0 * kPi * 329.6 * t));
                const float l = (float) (kick + snare * 0.9 + bass + pad);
                const float r = (float) (kick + snare + bass + pad * 0.8);
                b.setSample (0, i, l);
                b.setSample (1, i, r);
            }
        }
    };

    void tickTimers (juce::Component& c)
    {
        if (auto* editor = dynamic_cast<AdvancedLimiterEditor*> (&c))
            editor->timerCallback();
        for (auto* child : c.getChildren())
        {
            if (auto* t = dynamic_cast<juce::Timer*> (child))
                t->timerCallback();
            tickTimers (*child);
        }
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (img, out);
    }
}

class ScreenshotRender : public juce::UnitTest
{
public:
    ScreenshotRender() : juce::UnitTest ("Screenshots", "Screenshots") {}

    void runTest() override
    {
        beginTest ("Render editor stills and a GIF frame sequence");

        auto dirName = juce::SystemStats::getEnvironmentVariable ("ADVANCED_LIMITER_SHOT_DIR", "docs/images");
        juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile (dirName);
        outDir.createDirectory();
        auto framesDir = outDir.getChildFile ("frames");
        framesDir.deleteRecursively();
        framesDir.createDirectory();

        const double sr = 48000.0;
        const int block = 480;   // 10 ms
        Harness h (sr, block);
        h.set (ParamIDs::kOutputLevel, -1.0f);
        h.set (ParamIDs::kLoudnessTarget, 3.0f);   // Spotify / YouTube -14
        h.set (ParamIDs::kLimiterStyle, 4.0f);     // Modern
        h.set (ParamIDs::kInputGain, -6.0f);
        h.prepare();

        std::unique_ptr<juce::AudioProcessorEditor> editor (h.proc->createEditor());
        editor->setSize (Constants::kDefaultEditorWidth, Constants::kDefaultEditorHeight);

        Beat beat { sr };
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        auto runFor = [&] (double seconds, int framesEvery, std::function<void (int)> onFrame)
        {
            const int blocks = (int) std::lround (seconds * sr / block);
            for (int b = 0; b < blocks; ++b)
            {
                beat.render (buf);
                h.proc->processBlock (buf, midi);
                if (framesEvery > 0 && b % framesEvery == 0)
                {
                    tickTimers (*editor);
                    onFrame (b / framesEvery);
                }
            }
        };

        // GIF: input gain rises from -6 to +8 dB over 12 s (frames every 100 ms)
        int frame = 0;
        const double gifSeconds = 12.0;
        const int totalFrames = (int) (gifSeconds * 10.0);
        runFor (gifSeconds, 10, [&] (int)
        {
            const float gain = -6.0f + 14.0f * (float) frame / (float) totalFrames;
            h.set (ParamIDs::kInputGain, gain);
            savePng (*editor, framesDir.getChildFile ("frame_" + juce::String (frame).paddedLeft ('0', 3) + ".png"));
            ++frame;
        });

        // Still: back off to roughly the target, restart the integrated reading
        // and let it settle, then paint
        h.set (ParamIDs::kInputGain, 2.5f);
        h.proc->getLimiterEngine().getMeterData().resetLoudness();
        runFor (10.0, 0, nullptr);
        for (int i = 0; i < 40; ++i)
            tickTimers (*editor);   // meters' ballistics
        const bool ok = savePng (*editor, outDir.getChildFile ("editor-loudness-target.png"));
        expect (ok, "could not write the PNG");

        logMessage ("   wrote " + juce::String (frame) + " frames and a still to " + outDir.getFullPathName());
        editor.reset();
    }
};

static ScreenshotRender screenshotRender;
