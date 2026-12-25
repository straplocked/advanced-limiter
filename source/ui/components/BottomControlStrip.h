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

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../LookAndFeel/ColourPalette.h"
#include "Knob.h"
#include <memory>
#include <vector>

class BottomControlStrip : public juce::Component
{
public:
    BottomControlStrip (juce::AudioProcessorValueTreeState& apvts, MIDILearnManager& midi);

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Shows the surround linking for more than two channels. */
    void setSurround (bool shouldShow);
    bool isSurround() const { return surround; }

    Knob& getOutputControl() { return outputLevel.knob; }

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
    };
    struct Toggle
    {
        explicit Toggle (const juce::String& text) : button (text) {}
        juce::TextButton button;
        std::unique_ptr<APVTS::ButtonAttachment> attachment;
    };

    void setup (LabelledKnob& knob, const char* parameterID, const juce::String& helpID);
    void setup (Choice& choice, const char* parameterID, const juce::String& text, const juce::StringArray& items, const juce::String& helpID);
    void setup (Toggle& toggle, const char* parameterID, const juce::String& helpID);

    APVTS& apvts;
    MIDILearnManager& midiLearn;
    bool surround = false;

    // Row 1
    Choice style, displayMode;
    LabelledKnob lookahead, attack, release, transientLink, releaseLink, transientAll, releaseAll, outputLevel;
    Toggle linkCentre { "C" }, linkLFE { "LFE" };

    // Row 2
    Toggle truePeak { "TP" }, dcFilter { "DC" }, unityGain { "UG" }, audition { "Aud" }, sidechain { "SC" }, midSide { "M/S" };
    Toggle dither { "Dither" };
    Choice ditherBits, noiseShape, oversampling, meterScale;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BottomControlStrip)
};
