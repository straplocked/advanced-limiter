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
#include "../../metering/ScrollingLevelHistory.h"
#include "../LookAndFeel/ColourPalette.h"
#include <functional>
#include <vector>

// Scrolling input, output and gain reduction, with the loudness as a line.
class LimiterDisplay : public juce::Component,
                       public juce::Timer
{
public:
    enum Mode { slowDown = 0, fast, slow, infinite, off };

    explicit LimiterDisplay (LevelMeterData& meterData);
    ~LimiterDisplay() override;

    void paint (juce::Graphics& g) override;
    void timerCallback() override;

    void setDisplayMode (int mode);
    void setMeterScale (int scale);         // MeterScales
    void setCeiling (float dB);

    /** The loudness line: 0 momentary, 1 short term, 2 integrated. */
    void setLoudness (int timeScale, bool showTarget, float targetLufs);

    /** Called for every new meter frame (this component is the only reader of the frame buffer). */
    std::function<void (const LimiterMeterFrame&)> onMeterFrame;

    /** What one pixel column shows. Columns count from the left. */
    struct Column
    {
        bool valid = false;
        ScrollingHistoryPoint point;
    };
    static std::vector<Column> makeColumns (const ScrollingLevelHistory& history, int mode, int width);

    /** The columns whose reduction gets a number: the deepest, not too close to each other. */
    static std::vector<int> findPeakLabels (const std::vector<Column>& columns, int minimumDistance, int maximumCount);

private:
    LevelMeterData& meterData;
    ScrollingLevelHistory history;
    int lastResetCount = 0;

    int displayMode = fast;
    int meterScale = 1;
    float ceiling = 0.0f;
    int loudnessTime = 0;
    bool targetVisible = false;
    float target = -14.0f;

    float levelToY (float dB, juce::Rectangle<float> area) const;
    void drawGrid (juce::Graphics& g, juce::Rectangle<float> area);
    void drawLevels (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns);
    void drawLoudness (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns);
    void drawPeakLabels (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LimiterDisplay)
};
