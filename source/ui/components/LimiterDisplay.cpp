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
        ++pendingPoints;

        repaint();
    }
}

void LimiterDisplay::setDisplayMode (int mode)
{
    if (mode != displayMode)
        scrollCacheValid = false;
    displayMode = mode;
}

void LimiterDisplay::setMeterScale (int scale)
{
    if (scale != meterScale)
        scrollCacheValid = false;
    meterScale = scale;
}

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

int LimiterDisplay::getDecimation() const
{
    switch (displayMode)
    {
        case 0: return 4;  // SlowDown
        case 2: return 2;  // Slow
        default: return 1; // Fast, Infinite
    }
}

void LimiterDisplay::drawScrollingData (juce::Graphics& g, juce::Rectangle<float> area)
{
    const float scale = (float) g.getInternalContext().getPhysicalPixelScaleFactor();
    const int w = juce::roundToInt (area.getWidth() * scale);
    const int h = juce::roundToInt (area.getHeight() * scale);
    if (w <= 0 || h <= 0)
        return;

    const int decimation = getDecimation();
    const auto local = juce::Rectangle<float> (0.0f, 0.0f, area.getWidth(), area.getHeight());

    if (! scrollCache.isValid() || scrollCache.getWidth() != w || scrollCache.getHeight() != h
        || std::abs (scrollCacheScale - scale) > 1.0e-4f)
    {
        scrollCache = juce::Image (juce::Image::ARGB, w, h, true);
        scrollCacheScale = scale;
        scrollCacheValid = false;
    }

    if (! scrollCacheValid)
    {
        // Full redraw (first frame, resize, scale or mode change).
        scrollCache.clear (scrollCache.getBounds());
        juce::Graphics ig (scrollCache);
        ig.addTransform (juce::AffineTransform::scale (scale));
        drawColumns (ig, local, 0, (int) local.getWidth());
        pendingPoints %= decimation;
        scrollCacheValid = true;
    }
    else if (pendingPoints >= decimation)
    {
        // Scroll by whole columns: one column per `decimation` history points.
        const int newColumns = pendingPoints / decimation;
        pendingPoints -= newColumns * decimation;
        const int shiftPx = juce::roundToInt ((float) newColumns * scale);

        if (newColumns >= (int) local.getWidth() || shiftPx >= w)
        {
            scrollCacheValid = false;
            drawScrollingData (g, area);
            return;
        }

        scrollCache.moveImageSection (0, 0, shiftPx, 0, w - shiftPx, h);
        scrollCache.clear ({ w - shiftPx, 0, shiftPx, h });

        juce::Graphics ig (scrollCache);
        ig.addTransform (juce::AffineTransform::scale (scale));
        ig.reduceClipRegion (juce::Rectangle<float> (local.getRight() - (float) newColumns, 0.0f,
                                                     (float) newColumns, local.getHeight()).getSmallestIntegerContainer());
        drawColumns (ig, local, 0, newColumns);
    }

    g.drawImage (scrollCache, area, juce::RectanglePlacement::stretchToFit);
}

void LimiterDisplay::drawColumns (juce::Graphics& g, juce::Rectangle<float> area, int firstPx, int numPx) const
{
    float scaleRange = getScaleRange();
    float topDB = 0.0f;
    float bottomDB = -scaleRange;

    const int decimation = getDecimation();
    const int lastPx = juce::jmin (firstPx + numPx, (int) area.getWidth());

    auto dbToY = [&] (float db) -> float
    {
        float clamped = juce::jlimit (bottomDB, topDB, db);
        float normalized = (clamped - bottomDB) / (topDB - bottomDB);
        return area.getBottom() - normalized * area.getHeight();
    };

    const float zeroY = dbToY (0.0f);
    const float pixelWidth = 1.0f;

    // Draw from right to left
    for (int px = firstPx; px < lastPx; ++px)
    {
        int histIdx = px * decimation;
        if (histIdx >= history.getSize())
            break;

        auto pt = history.getPointFromEnd (histIdx);
        float x = area.getRight() - (float) px - 1.0f;

        if (x < area.getX())
            break;

        // Input level: green fill from bottom upward
        if (pt.inputLevel > bottomDB)
        {
            float inY = dbToY (pt.inputLevel);
            g.setColour (ColourPalette::inputLevel().withAlpha (0.3f));
            g.fillRect (x, inY, pixelWidth, area.getBottom() - inY);
        }

        // Output level: lime fill overlaid
        if (pt.outputLevel > bottomDB)
        {
            float outY = dbToY (pt.outputLevel);
            g.setColour (ColourPalette::outputLevel().withAlpha (0.5f));
            g.fillRect (x, outY, pixelWidth, area.getBottom() - outY);
        }

        // Gain reduction: orange fill from 0 dB downward
        if (pt.gainReduction < -0.01f)
        {
            float grY = dbToY (pt.gainReduction);
            if (grY > zeroY)
            {
                g.setColour (ColourPalette::gainReductionFill());
                g.fillRect (x, zeroY, pixelWidth, grY - zeroY);

                // Orange line at bottom of GR
                g.setColour (ColourPalette::gainReduction());
                g.fillRect (x, grY - 0.5f, pixelWidth, 1.0f);
            }
        }
    }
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
