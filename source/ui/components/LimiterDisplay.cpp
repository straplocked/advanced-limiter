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
#include "../../metering/MeterScales.h"
#include "../../utils/Constants.h"
#include <algorithm>
#include <cmath>
#include <pfs_core/pfs_core.h>

LimiterDisplay::LimiterDisplay (LevelMeterData& md)
    : meterData (md), lastResetCount (md.getLoudnessResetCount())
{
    meterData.readHistory ([] (const ScrollingHistoryPoint&) {});      // from before the window opened
    startTimerHz (Constants::kUITimerHz);
}

LimiterDisplay::~LimiterDisplay()
{
    stopTimer();
}

void LimiterDisplay::timerCallback()
{
    if (const int resets = meterData.getLoudnessResetCount(); resets != lastResetCount)
    {
        lastResetCount = resets;
        history.resetOverview();
    }

    const auto before = history.getNumPushed();
    meterData.readHistory ([this] (const ScrollingHistoryPoint& point) { history.push (point); });

    if (meterData.swapAndCache() && onMeterFrame)
        onMeterFrame (meterData.getLatestFrame());

    if (displayMode != off && history.getNumPushed() != before && isVisible())
        repaint();
}

void LimiterDisplay::setDisplayMode (int mode)
{
    displayMode = mode;
    repaint();
}

void LimiterDisplay::setMeterScale (int scale)
{
    meterScale = scale;
    repaint();
}

void LimiterDisplay::setCeiling (float dB)
{
    if (std::exchange (ceiling, dB) != dB)
        repaint();
}

void LimiterDisplay::setLoudness (int timeScale, bool showTarget, float targetLufs)
{
    loudnessTime = timeScale;
    targetVisible = showTarget;
    target = targetLufs;
}

std::vector<LimiterDisplay::Column> LimiterDisplay::makeColumns (const ScrollingLevelHistory& history, int mode, int width)
{
    std::vector<Column> columns ((size_t) std::max (0, width));
    if (width <= 0 || mode == off)
        return columns;

    if (mode == infinite)
    {
        // Everything since the reset, stretched only once it no longer fits
        const int size = history.getOverviewSize();
        const double step = std::max (1.0, (double) size / width);
        for (int x = 0; x < width; ++x)
        {
            const int from = (int) (x * step), to = std::min (size, std::max (from + 1, (int) ((x + 1) * step)));
            if (from >= size)
                break;
            auto& column = columns[(size_t) x];
            column = { true, history.getOverviewPoint (from) };
            for (int i = from + 1; i < to; ++i)
                column.point.merge (history.getOverviewPoint (i));
        }
        return columns;
    }

    if (mode == slowDown)
    {
        // Starts as fast as Fast on the right and slows down on its way to the
        // left, where two minutes ago is
        constexpr double curve = 4.0;
        const double scale = (double) ScrollingLevelHistory::kRecentSize / (std::exp (curve) - 1.0);
        auto age = [&] (int fromRight) { return (int64_t) std::llround (scale * (std::exp (curve * fromRight / width) - 1.0)); };
        for (int i = 0; i < width; ++i)
        {
            auto& column = columns[(size_t) (width - 1 - i)];
            column.valid = history.getRecent (age (i), age (i + 1), column.point);
        }
        return columns;
    }

    // Columns start at fixed moments, so that peaks keep their shape as they move
    const int64_t step = mode == slow ? 4 : 1;
    const int64_t total = history.getNumPushed();
    const int64_t newest = total - total % step;            // start of the newest column
    for (int i = 0; i < width; ++i)
    {
        const int64_t start = newest - i * step, end = std::min (total, start + step);
        if (start < 0)
            break;
        if (end <= start)
            continue;
        auto& column = columns[(size_t) (width - 1 - i)];
        column.valid = history.getRecent (total - end, total - start, column.point);
    }
    return columns;
}

std::vector<int> LimiterDisplay::findPeakLabels (const std::vector<Column>& columns, int minimumDistance, int maximumCount)
{
    std::vector<int> candidates;
    const int size = (int) columns.size();
    auto reduction = [&] (int x) { return x >= 0 && x < size && columns[(size_t) x].valid ? columns[(size_t) x].point.gainReduction : 0.0f; };
    for (int x = 0; x < size; ++x)
        if (reduction (x) < -0.5f && reduction (x) < reduction (x - 1) && reduction (x) <= reduction (x + 1))
            candidates.push_back (x);

    std::stable_sort (candidates.begin(), candidates.end(), [&] (int a, int b) { return reduction (a) < reduction (b); });

    std::vector<int> chosen;
    for (int x : candidates)
    {
        if ((int) chosen.size() >= maximumCount)
            break;
        if (std::none_of (chosen.begin(), chosen.end(), [&] (int other) { return std::abs (other - x) < minimumDistance; }))
            chosen.push_back (x);
    }
    return chosen;
}

float LimiterDisplay::levelToY (float dB, juce::Rectangle<float> area) const
{
    const float range = MeterScales::get (meterScale).range;
    return area.getY() + area.getHeight() * juce::jlimit (0.0f, 1.0f, -dB / range);
}

void LimiterDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (ColourPalette::curveArea());
    g.fillRect (bounds);
    g.setColour (ColourPalette::screenShadow());
    g.drawRect (bounds, 1.0f);
    g.setColour (ColourPalette::screenHighlight());
    g.drawLine (bounds.getX() + 1.0f, bounds.getBottom() - 0.5f, bounds.getRight() - 1.0f, bounds.getBottom() - 0.5f, 0.5f);

    // Labels to the left, the loudness bar over the bottom
    const auto area = bounds.withTrimmedLeft (40.0f).withTrimmedBottom ((float) Constants::kLoudnessPanelHeight).reduced (1.0f, 1.0f);
    drawGrid (g, area);
    if (displayMode == off)
        return;

    const auto columns = makeColumns (history, displayMode, (int) area.getWidth());
    drawLevels (g, area, columns);
    if (meterScale == MeterScales::kLoudness)
        drawLoudness (g, area, columns);
    drawPeakLabels (g, area, columns);
}

void LimiterDisplay::drawGrid (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto& scale = MeterScales::get (meterScale);
    g.setFont (pfs::Fonts::getBody (9.0f));

    for (float db = MeterScales::firstGridLine (meterScale); db >= -scale.range; db -= MeterScales::gridStep (meterScale))
    {
        const float y = levelToY (db, area);
        const int label = juce::roundToInt (db + scale.labelOffset);
        g.setColour (label == 0 || label % 12 == 0 ? ColourPalette::gridLineStrong() : ColourPalette::gridLine());
        g.drawLine (area.getX(), y, area.getRight(), y, 0.5f);

        g.setColour (ColourPalette::axisText());
        const float labelY = juce::jlimit (area.getY(), area.getBottom() - 13.0f, y - 7.0f);
        g.drawText ((label > 0 ? "+" : "") + juce::String (label), juce::Rectangle<float> (area.getX() - 38.0f, labelY, 33.0f, 14.0f),
                    juce::Justification::centredRight);
    }

    // The ceiling
    g.setColour (ColourPalette::ceilingLine().withAlpha (0.5f));
    g.fillRect (area.getX(), levelToY (ceiling, area) - 0.5f, area.getWidth(), 1.0f);
}

void LimiterDisplay::drawLevels (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns)
{
    // One fill call per colour instead of one per column and layer
    juce::RectangleList<float> input, output, reduction, reductionEdge;
    for (auto* list : { &input, &output, &reduction, &reductionEdge })
        list->ensureStorageAllocated ((int) columns.size());

    const float bottom = area.getBottom(), top = area.getY();
    float lastEdge = top;
    for (size_t i = 0; i < columns.size(); ++i)
    {
        if (! columns[i].valid)
            continue;
        const auto& point = columns[i].point;
        const float x = area.getX() + (float) i;
        const float inY = levelToY (point.inputLevel, area), outY = levelToY (point.outputLevel, area);
        if (inY < bottom)
            input.addWithoutMerging ({ x, inY, 1.0f, bottom - inY });
        if (outY < bottom)
            output.addWithoutMerging ({ x, outY, 1.0f, bottom - outY });
        if (point.gainReduction < -0.01f)
        {
            const float y = levelToY (point.gainReduction, area);
            reduction.addWithoutMerging ({ x, top, 1.0f, y - top });
            const float from = std::min (lastEdge, y), to = std::max (lastEdge, y);
            reductionEdge.addWithoutMerging ({ x, from - 0.5f, 1.0f, to - from + 1.0f });
            lastEdge = y;
        }
        else
        {
            lastEdge = top;
        }
    }

    // Fading towards the bottom keeps the grid readable behind dense material
    auto fade = [&] (juce::Colour colour, float atTop, float atBottom)
    {
        g.setGradientFill (juce::ColourGradient::vertical (colour.withAlpha (atTop), top, colour.withAlpha (atBottom), bottom));
    };
    fade (ColourPalette::inputLevel(), 0.4f, 0.1f);
    g.fillRectList (input);
    fade (ColourPalette::outputLevel(), 0.45f, 0.12f);
    g.fillRectList (output);
    g.setColour (ColourPalette::gainReduction().withAlpha (0.35f));
    g.fillRectList (reduction);
    g.setColour (ColourPalette::gainReduction());
    g.fillRectList (reductionEdge);
}

void LimiterDisplay::drawLoudness (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns)
{
    if (targetVisible)
    {
        const float dash[] = { 5.0f, 4.0f };
        const float y = levelToY (target, area);
        g.setColour (ColourPalette::loudnessTarget().withAlpha (0.8f));
        g.drawDashedLine ({ area.getX(), y, area.getRight(), y }, dash, 2, 1.0f);
    }

    juce::Path line;
    bool drawing = false;
    for (size_t i = 0; i < columns.size(); ++i)
    {
        const auto& p = columns[i].point;
        const float lufs = loudnessTime == 0 ? p.momentary : loudnessTime == 1 ? p.shortTerm : p.integrated;
        if (! columns[i].valid || lufs <= -99.0f)
        {
            drawing = false;
            continue;
        }
        const juce::Point<float> point (area.getX() + (float) i + 0.5f, levelToY (lufs, area));
        if (drawing)
            line.lineTo (point);
        else
            line.startNewSubPath (point);
        drawing = true;
    }
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.strokePath (line, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved));
    g.setColour (ColourPalette::textBright());
    g.strokePath (line, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
}

void LimiterDisplay::drawPeakLabels (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<Column>& columns)
{
    constexpr float width = 38.0f, height = 15.0f;
    g.setFont (pfs::Fonts::getBold (10.0f));
    for (int index : findPeakLabels (columns, 64, 10))
    {
        const float reduction = columns[(size_t) index].point.gainReduction;
        const float x = area.getX() + (float) index + 0.5f, y = levelToY (reduction, area);
        const float labelX = juce::jlimit (area.getX(), area.getRight() - width, x - width * 0.5f);
        const float labelY = std::min (y + 4.0f, area.getBottom() - height);
        const juce::Rectangle<float> label (labelX, labelY, width, height);

        g.setColour (ColourPalette::controlBar().withAlpha (0.8f));
        g.fillRoundedRectangle (label, 3.0f);
        g.setColour (ColourPalette::grPeakLabel());
        g.drawText (pfs::ValueText::fixed (reduction, 1), label, juce::Justification::centred, false);
        g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
    }
}
