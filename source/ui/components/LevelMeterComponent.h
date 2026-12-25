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
#include "../../metering/LevelMeterData.h"
#include "../../metering/PeakHoldCalculator.h"
#include "../LookAndFeel/ColourPalette.h"
#include <array>
#include <functional>

// Input, output (one bar per channel, with peak and RMS) and gain reduction.
// On the Loudness scale the input makes room for a loudness meter.
class LevelMeterComponent : public juce::Component,
                            public juce::SettableTooltipClient
{
public:
    LevelMeterComponent();

    void paint (juce::Graphics& g) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;

    void setFrame (const LimiterMeterFrame& newFrame);
    void setMeterScale (int scale);         // MeterScales

    struct Settings
    {
        float ceiling = 0.0f;
        bool truePeak = true;               // the peak number and marks show true peaks
        bool unityGain = false;             // meters turn yellow
        int loudnessTime = 0;               // 0 momentary, 1 short term, 2 integrated
        float loudnessRange = 9.0f;         // LU above the target
        bool relative = false;              // LU from the target instead of LUFS
        float target = -23.0f;
    };
    void setSettings (const Settings& newSettings) { settings = newSettings; }

    std::function<void()> onPeakReset;
    std::function<void()> onPeakTypeClicked;

    /** Highest peak of all channels since the last reset. */
    float getHighestPeak() const;

private:
    using Area = juce::Rectangle<float>;

    int meterScale = 1;
    LimiterMeterFrame frame;
    Settings settings;
    std::array<PeakHoldCalculator, ChannelConfig::kMaxChannels> peakHold;
    Area peakArea, peakTypeArea;

    float levelToY (float dB, Area area) const;
    juce::Colour levelColour (float dB) const;
    void drawLevelBar (juce::Graphics& g, Area area, float peak, float rms);
    void drawOutputs (juce::Graphics& g, Area area, bool named);
    void drawReduction (juce::Graphics& g, Area area);
    void drawScaleLabels (juce::Graphics& g, Area area);
    void drawPeakReadout (juce::Graphics& g, Area area);
    void drawLoudnessNumbers (juce::Graphics& g, Area area);
    void drawLoudnessMeter (juce::Graphics& g, Area area);
    float currentLoudness() const;
    juce::String loudnessText (float lufs) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelMeterComponent)
};
