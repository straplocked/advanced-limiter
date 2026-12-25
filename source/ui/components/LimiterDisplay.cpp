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

#include "LimiterDisplay.h"
#include "../../utils/Constants.h"
#include <cmath>
#include <algorithm>
#include <pfs_core/pfs_core.h>

LimiterDisplay::LimiterDisplay (LevelMeterData& md)
    : meterData (md)
{
    history.prepare (Constants::kScrollingHistorySize);
    startTimerHz (Constants::kUITimerHz);
}

LimiterDisplay::~LimiterDisplay()
{
    stopTimer();
}

void LimiterDisplay::timerCallback()
{
    if (displayMode == 4) // Off
        return;

    // LimiterDisplay is the sole TripleBuffer consumer; other components read the cached frame
    if (meterData.swapAndCache())
    {
        const auto& frame = meterData.getLatestFrame();
        ScrollingHistoryPoint pt;
        pt.inputLevel = std::max (frame.inputL, frame.inputR);
        pt.outputLevel = std::max (frame.outputL, frame.outputR);
        pt.gainReduction = std::min (frame.grL, frame.grR);
        history.push (pt);

        // The loudness panel covers the bottom strip with an 85% opaque bar
        // and refreshes itself 10x a second. Repainting that strip from here
        // as well forced the panel (text and all) to redraw ~34x a second.
        repaint (getLocalBounds().withTrimmedBottom (Constants::kLoudnessPanelHeight));
    }
}

void LimiterDisplay::setDisplayMode (int mode) { displayMode = mode; }
void LimiterDisplay::setMeterScale (int scale) { meterScale = scale; }

float LimiterDisplay::getScaleRange() const
{
    if (meterScale >= 0 && meterScale < 6)
        return Constants::kMeterScaleRanges[meterScale];
    return 32.0f;
}

void LimiterDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Background
    g.setColour (ColourPalette::curveArea());
    g.fillRect (bounds);

    // Inset border
    g.setColour (ColourPalette::screenShadow());
    g.drawRect (bounds, 1.0f);
    g.setColour (ColourPalette::screenHighlight());
    g.drawLine (bounds.getX() + 1.0f, bounds.getBottom() - 0.5f,
                bounds.getRight() - 1.0f, bounds.getBottom() - 0.5f, 0.5f);

    // Draw area with left margin for labels
    float leftMargin = 40.0f;
    auto drawArea = bounds.withTrimmedLeft (leftMargin).reduced (1.0f, 1.0f);

    drawGrid (g, drawArea);

    if (displayMode != 4)
    {
        drawScrollingData (g, drawArea);
        drawGRPeakLabels (g, drawArea);
    }
}

void LimiterDisplay::resized()
{
    // No child components to layout
}

void LimiterDisplay::drawGrid (juce::Graphics& g, juce::Rectangle<float> area)
{
    float scaleRange = getScaleRange();
    float topDB = 0.0f;
    float bottomDB = -scaleRange;

    g.setFont (pfs::Fonts::getBody (9.0f));

    // Draw horizontal lines at every 6 dB (or 3 dB for small scales)
    float stepDB = (scaleRange <= 16.0f) ? 3.0f : 6.0f;

    for (float db = topDB; db >= bottomDB; db -= stepDB)
    {
        float normalized = (db - bottomDB) / (topDB - bottomDB);
        float y = area.getBottom() - normalized * area.getHeight();

        bool isStrong = (std::fmod (std::abs (db), 12.0f) < 0.1f) || (db == 0.0f);
        g.setColour (isStrong ? ColourPalette::gridLineStrong() : ColourPalette::gridLine());
        g.drawLine (area.getX(), y, area.getRight(), y, 0.5f);

        // Label on left side (in margin)
        g.setColour (ColourPalette::axisText());
        juce::String label = (db == 0.0f) ? "0" : juce::String ((int) db);
        // The loudness bar overlays the bottom kLoudnessPanelHeight px of the
        // graph, so a grid line there is hidden: skip its label (it used to
        // show a half-covered "-30"). Keep the top "0" inside the graph.
        const float visibleBottom = area.getBottom() - (float) Constants::kLoudnessPanelHeight;
        if (y > visibleBottom - 4.0f)
            continue;
        const float labelY = juce::jlimit (area.getY(), visibleBottom - 15.0f, y - 7.0f);
        g.drawText (label, area.getX() - 38.0f, labelY, 33.0f, 14.0f,
                    juce::Justification::centredRight);
    }

    // 0 dB line (ceiling reference) drawn in red
    float zeroY = area.getY();
    g.setColour (ColourPalette::ceilingLine().withAlpha (0.4f));
    g.drawLine (area.getX(), zeroY, area.getRight(), zeroY, 1.0f);
}

void LimiterDisplay::drawScrollingData (juce::Graphics& g, juce::Rectangle<float> area)
{
    float scaleRange = getScaleRange();
    float topDB = 0.0f;
    float bottomDB = -scaleRange;

    int pointsToShow = juce::jmin (history.getSize(), (int) area.getWidth());
    if (pointsToShow <= 0)
        return;

    // Decimation factor based on display mode
    int decimation = 1;
    switch (displayMode)
    {
        case 0: decimation = 4; break;  // SlowDown
        case 1: decimation = 1; break;  // Fast
        case 2: decimation = 2; break;  // Slow
        case 3: decimation = 1; break;  // Infinite (no decay)
        default: break;
    }

    auto dbToY = [&] (float db) -> float
    {
        float clamped = juce::jlimit (bottomDB, topDB, db);
        float normalized = (clamped - bottomDB) / (topDB - bottomDB);
        return area.getBottom() - normalized * area.getHeight();
    };

    // Group the 1 px columns by colour: one fill call per colour instead of
    // one colour change + fill per column per layer.
    const float bottom = area.getBottom();
    const float zeroY = dbToY (0.0f);
    juce::RectangleList<float> inputRects, outputRects, grFillRects, grLineRects;
    inputRects.ensureStorageAllocated (pointsToShow);
    outputRects.ensureStorageAllocated (pointsToShow);

    for (int px = 0; px < pointsToShow; ++px)
    {
        int histIdx = px * decimation;
        if (histIdx >= history.getSize())
            break;

        auto pt = history.getPointFromEnd (histIdx);
        float x = area.getRight() - (float) px - 1.0f;
        if (x < area.getX())
            break;

        if (pt.inputLevel > bottomDB)
        {
            const float inY = dbToY (pt.inputLevel);
            inputRects.addWithoutMerging ({ x, inY, 1.0f, bottom - inY });
        }
        if (pt.outputLevel > bottomDB)
        {
            const float outY = dbToY (pt.outputLevel);
            outputRects.addWithoutMerging ({ x, outY, 1.0f, bottom - outY });
        }
        if (pt.gainReduction < -0.01f)
        {
            const float grY = dbToY (pt.gainReduction);
            if (grY > zeroY)
            {
                grFillRects.addWithoutMerging ({ x, zeroY, 1.0f, grY - zeroY });
                grLineRects.addWithoutMerging ({ x, grY - 0.5f, 1.0f, 1.0f });
            }
        }
    }

    g.setColour (ColourPalette::inputLevel().withAlpha (0.3f));
    g.fillRectList (inputRects);
    g.setColour (ColourPalette::outputLevel().withAlpha (0.5f));
    g.fillRectList (outputRects);
    g.setColour (ColourPalette::gainReductionFill());
    g.fillRectList (grFillRects);
    g.setColour (ColourPalette::gainReduction());
    g.fillRectList (grLineRects);
}

void LimiterDisplay::drawGRPeakLabels (juce::Graphics& g, juce::Rectangle<float> area)
{
    // Find the peak GR in the visible history
    float scaleRange = getScaleRange();
    float topDB = 0.0f;
    float bottomDB = -scaleRange;
    int pointsToShow = juce::jmin (history.getSize(), (int) area.getWidth());

    float peakGR = 0.0f;
    int peakIdx = 0;

    for (int i = 0; i < pointsToShow; ++i)
    {
        auto pt = history.getPointFromEnd (i);
        if (pt.gainReduction < peakGR)
        {
            peakGR = pt.gainReduction;
            peakIdx = i;
        }
    }

    if (peakGR > -0.1f)
        return; // No significant GR

    // Position label at peak point
    float x = area.getRight() - (float) peakIdx - 1.0f;
    float normalized = (peakGR - bottomDB) / (topDB - bottomDB);
    float y = area.getBottom() - normalized * area.getHeight();

    // Draw GR peak value label
    juce::String grText = pfs::ValueText::fixed (peakGR, 1) + " dB";
    g.setFont (pfs::Fonts::getBold (10.0f));
    g.setColour (ColourPalette::grPeakLabel());

    float labelW = 55.0f;
    float labelH = 15.0f;
    float labelX = juce::jlimit (area.getX(), area.getRight() - labelW, x - labelW * 0.5f);
    float labelY = y - labelH - 4.0f;

    if (labelY < area.getY())
        labelY = y + 4.0f;

    // Background pill
    auto labelBounds = juce::Rectangle<float> (labelX, labelY, labelW, labelH);
    g.setColour (ColourPalette::controlBar().withAlpha (0.8f));
    g.fillRoundedRectangle (labelBounds, 3.0f);
    g.setColour (ColourPalette::grPeakLabel());
    g.drawText (grText, labelBounds, juce::Justification::centred, false);

    // Small marker dot at peak
    g.setColour (ColourPalette::grPeakLabel());
    g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
}
