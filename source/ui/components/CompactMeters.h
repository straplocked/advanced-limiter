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
#include "../../metering/MeterScales.h"
#include "../LookAndFeel/ColourPalette.h"
#include <pfs_core/pfs_core.h>

// Gain reduction, output and loudness as wide bars: what the mini view shows
// in place of the display.
class CompactMeters : public juce::Component
{
public:
    static constexpr int kHeight = 58;

    CompactMeters() { setComponentID ("meters.levels"); }

    void setFrame (const LimiterMeterFrame& newFrame, int newScale, float newCeiling)
    {
        frame = newFrame;
        scale = newScale;
        ceiling = newCeiling;
        if (isVisible())
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (ColourPalette::curveArea());
        auto area = getLocalBounds().reduced (10, 6);
        drawLoudness (g, area.removeFromRight (150));
        area.removeFromRight (12);
        auto top = area.removeFromTop (area.getHeight() / 2).withTrimmedBottom (2);
        auto bottom = area.withTrimmedTop (2);

        auto reduction = drawFrame (g, top, "GR", frame.grMeter);
        g.setColour (ColourPalette::gainReduction());
        g.fillRect (reduction.removeFromRight (reduction.getWidth() * (1.0f - position (frame.grMeter))));     // falls from the right

        const auto last = (size_t) (frame.numChannels > 1 ? 1 : 0);
        auto output = drawFrame (g, bottom, "OUT", std::max (frame.outputMeter[0], frame.outputMeter[last]));
        const float half = (output.getHeight() - 1.0f) * 0.5f;
        drawLevel (g, output.withHeight (half), 0);
        drawLevel (g, output.withTrimmedTop (half + 1.0f), last);
        g.setColour (ColourPalette::ceilingLine());
        g.fillRect (output.getX() + output.getWidth() * position (ceiling) - 0.5f, output.getY(), 1.0f, output.getHeight());
    }

private:
    juce::Rectangle<float> drawFrame (juce::Graphics& g, juce::Rectangle<int> area, const char* name, float value)
    {
        g.setFont (pfs::Fonts::getBody (10.0f));
        g.setColour (ColourPalette::axisText());
        g.drawText (name, area.removeFromLeft (30), juce::Justification::centredLeft);
        g.setFont (pfs::Fonts::getMono (12.0f));
        g.setColour (ColourPalette::textBright());
        g.drawText (value <= Constants::kMeterMinDB ? juce::String ("---") : pfs::ValueText::fixed (value, 1),
                    area.removeFromRight (46), juce::Justification::centredRight);
        g.setColour (ColourPalette::background());
        g.fillRect (area);
        g.setColour (ColourPalette::gridLineStrong());
        g.drawRect (area);
        return area.reduced (1).toFloat();
    }

    void drawLevel (juce::Graphics& g, juce::Rectangle<float> bar, size_t channel)
    {
        g.setColour (ColourPalette::outputLevel().withAlpha (0.4f));
        g.fillRect (bar.withWidth (bar.getWidth() * position (frame.outputMeter[channel])));
        g.setColour (ColourPalette::meterGreen());
        g.fillRect (bar.withWidth (bar.getWidth() * position (frame.outputRms[channel])));
    }

    void drawLoudness (juce::Graphics& g, juce::Rectangle<int> area)
    {
        auto line = [&] (const char* name, float value, juce::Rectangle<int> row)
        {
            g.setFont (pfs::Fonts::getBody (10.0f));
            g.setColour (ColourPalette::axisText());
            g.drawText (name, row.removeFromLeft (80), juce::Justification::centredLeft);
            g.setFont (pfs::Fonts::getMono (12.0f));
            g.setColour (ColourPalette::textBright());
            g.drawText (value <= -99.0f ? juce::String ("---") : pfs::ValueText::fixed (value, 1), row, juce::Justification::centredRight);
        };
        const int height = area.getHeight() / 2;
        line ("Short LUFS", frame.shortTermLUFS, area.removeFromTop (height));
        line ("Int. LUFS", frame.integratedLUFS, area);
    }

    float position (float dB) const { return juce::jlimit (0.0f, 1.0f, 1.0f + dB / MeterScales::get (scale).range); }

    LimiterMeterFrame frame;
    int scale = 1;
    float ceiling = 0.0f;
};
