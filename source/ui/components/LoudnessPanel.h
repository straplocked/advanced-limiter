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
#include "../../metering/LevelMeterData.h"
#include "../../metering/LoudnessTargets.h"
#include "../LookAndFeel/ColourPalette.h"
#include "../LookAndFeel/Fonts.h"

class LoudnessPanel : public juce::Component,
                      public juce::Timer
{
public:
    explicit LoudnessPanel (LevelMeterData& meterData);
    ~LoudnessPanel() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;

    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;

    /** Reads the Loudness Target and Output Level parameters on the UI timer,
        and lets a click on the target readout choose a target preset. */
    void attachToParameters (juce::AudioProcessorValueTreeState& apvts);

    void setLoudnessTarget (int target);   // index into LoudnessTargets::kPresets
    void setLoudnessValues (float m, float s, float i, float range);

    std::function<void()> onResetClicked;

private:
    LevelMeterData& meterData;
    juce::TextButton resetButton { "Rst" };

    float momentary = -100.0f;
    float shortTerm = -100.0f;
    float integrated = -100.0f;
    float lra = 0.0f;
    float peakGR = 0.0f;
    float avgGR = 0.0f;
    int clipCount = 0;
    int loudnessTarget = 0;
    float truePeakMax = -100.0f;
    float ceilingDb = 0.0f;

    juce::RangedAudioParameter* targetParam = nullptr;
    std::atomic<float>* rawTarget = nullptr;
    std::atomic<float>* rawCeiling = nullptr;
    juce::Rectangle<float> targetArea;     // clickable target readout (set in paint)

    void showTargetMenu();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessPanel)
};
