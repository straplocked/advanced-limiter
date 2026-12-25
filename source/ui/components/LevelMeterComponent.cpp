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

#include "LevelMeterComponent.h"
#include "../../metering/LoudnessTargets.h"
#include "../../metering/MeterScales.h"
#include "../../utils/Constants.h"
#include <algorithm>
#include <cmath>
#include <pfs_core/pfs_core.h>

LevelMeterComponent::LevelMeterComponent()
{
    setComponentID ("meters.levels");
    for (auto& hold : peakHold)
        hold.prepare ((double) Constants::kUITimerHz);
}

void LevelMeterComponent::setFrame (const LimiterMeterFrame& newFrame)
{
    frame = newFrame;
    for (int ch = 0; ch < frame.numChannels; ++ch)
        peakHold[(size_t) ch].process (frame.outputMeter[(size_t) ch]);
    if (isVisible())
        repaint();
}

void LevelMeterComponent::setMeterScale (int scale)
{
    meterScale = scale;
    repaint();
}

void LevelMeterComponent::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;
    if (peakTypeArea.contains (e.position) && onPeakTypeClicked)
        onPeakTypeClicked();
    else if (peakArea.contains (e.position) && onPeakReset)
        onPeakReset();
}

void LevelMeterComponent::mouseMove (const juce::MouseEvent& e)
{
    const bool clickable = peakArea.contains (e.position) || peakTypeArea.contains (e.position);
    setMouseCursor (clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

float LevelMeterComponent::getHighestPeak() const
{
    const auto& peaks = settings.truePeak ? frame.outputTruePeak : frame.outputPeak;
    return *std::max_element (peaks.begin(), peaks.begin() + std::max (1, frame.numChannels));
}

float LevelMeterComponent::levelToY (float dB, Area area) const
{
    return area.getY() + area.getHeight() * juce::jlimit (0.0f, 1.0f, -dB / MeterScales::get (meterScale).range);
}

juce::Colour LevelMeterComponent::levelColour (float dB) const
{
    if (settings.unityGain)
        return ColourPalette::meterYellow();
    if (MeterScales::isKSystem (meterScale))
    {
        // K-system: green up to 0, amber to +4, red above
        const float k = dB + MeterScales::get (meterScale).labelOffset;
        return k > 4.0f ? ColourPalette::meterRed() : k > 0.0f ? ColourPalette::meterYellow() : ColourPalette::meterGreen();
    }
    return dB > settings.ceiling + 0.05f ? ColourPalette::meterRed() : ColourPalette::meterGreen();
}

void LevelMeterComponent::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (ColourPalette::curveArea());
    g.fillRoundedRectangle (bounds, 3.0f);

    auto area = bounds.reduced (4.0f, 3.0f);
    const bool loudness = meterScale == MeterScales::kLoudness;
    if (loudness)
        drawLoudnessNumbers (g, area.removeFromTop (62.0f));
    drawPeakReadout (g, area.removeFromTop (17.0f));

    auto names = area.removeFromTop (13.0f);
    auto readout = area.removeFromBottom (15.0f);
    area.removeFromTop (2.0f);
    names.removeFromLeft (20.0f);

    auto name = [&] (const char* text, float width)
    {
        g.setFont (pfs::Fonts::getBody (9.0f));
        g.setColour (ColourPalette::axisText());
        g.drawText (text, names.removeFromLeft (width), juce::Justification::centred);
        names.removeFromLeft (3.0f);
    };

    const auto labels = area.removeFromLeft (20.0f);
    if (loudness)
    {
        const float reductionWidth = 12.0f, outputWidth = frame.numChannels > 2 ? 34.0f : 16.0f;
        auto loudnessArea = area.removeFromLeft (area.getWidth() - reductionWidth - outputWidth - 6.0f);
        name (settings.relative ? "LU" : "LUFS", loudnessArea.getWidth());
        name ("Out", outputWidth);
        name ("GR", reductionWidth + 6.0f);
        drawLoudnessMeter (g, loudnessArea.withLeft (labels.getX()));
        area.removeFromLeft (3.0f);
        drawOutputs (g, area.removeFromLeft (outputWidth), false);
        area.removeFromLeft (3.0f);
        drawReduction (g, area);
    }
    else
    {
        drawScaleLabels (g, labels);
        const bool surround = frame.numChannels > 2;
        const float bar = (area.getWidth() - 6.0f) / 5.0f;
        const float reductionWidth = surround ? 10.0f : bar;
        if (! surround)
        {
            name ("In", 2.0f * bar);
            auto input = area.removeFromLeft (2.0f * bar);
            drawLevelBar (g, input.removeFromLeft (bar).withTrimmedRight (1.0f), frame.inputMeterL, Constants::kMeterMinDB);
            drawLevelBar (g, input.withTrimmedRight (1.0f), frame.inputMeterR, Constants::kMeterMinDB);
            area.removeFromLeft (3.0f);
        }
        const auto output = area.removeFromLeft (area.getWidth() - reductionWidth - 3.0f);
        // Channel names need room: up to 5.1 at the normal width
        const bool named = surround && output.getWidth() / (float) frame.numChannels >= 10.0f;
        if (! named)
            name ("Out", output.getWidth());
        drawOutputs (g, output, named);
        area.removeFromLeft (3.0f);
        if (! surround)
            name ("GR", reductionWidth);
        drawReduction (g, area);
    }

    g.setFont (pfs::Fonts::getMono (9.5f));
    g.setColour (ColourPalette::gainReduction());
    g.drawText (pfs::ValueText::fixed (frame.grMeter, 1) + " dB", readout, juce::Justification::centred);

    g.setColour (ColourPalette::gridLine());
    g.drawRoundedRectangle (bounds, 3.0f, 0.5f);
}

void LevelMeterComponent::drawPeakReadout (juce::Graphics& g, Area area)
{
    // Which peaks, then how high. A click on the number starts again.
    peakTypeArea = area.removeFromLeft (22.0f);
    peakArea = area;
    const float peak = getHighestPeak();

    g.setColour (settings.truePeak ? ColourPalette::meterGreen().withAlpha (0.22f) : ColourPalette::knobBackground());
    g.fillRoundedRectangle (peakTypeArea.reduced (1.0f, 2.0f), 3.0f);
    g.setFont (pfs::Fonts::getBold (9.0f));
    g.setColour (settings.truePeak ? ColourPalette::meterGreen() : ColourPalette::textDim());
    g.drawText ("TP", peakTypeArea, juce::Justification::centred);

    g.setColour (peak > 0.0f                          ? ColourPalette::meterRed()
                 : peak > settings.ceiling + 0.05f    ? ColourPalette::gainReduction()
                 : settings.truePeak                  ? ColourPalette::meterGreen()
                                                      : ColourPalette::textBright());
    g.setFont (pfs::Fonts::getMono (11.0f));
    g.drawText (peak > -99.0f ? pfs::ValueText::fixed (peak, 1) + (settings.truePeak ? " dBTP" : " dB") : juce::String ("---"),
                peakArea, juce::Justification::centred);
}

void LevelMeterComponent::drawScaleLabels (juce::Graphics& g, Area area)
{
    const auto& scale = MeterScales::get (meterScale);
    g.setFont (pfs::Fonts::getBody (8.0f));
    g.setColour (ColourPalette::axisText());
    for (float db = MeterScales::firstGridLine (meterScale); db >= -scale.range; db -= MeterScales::gridStep (meterScale))
    {
        const int label = juce::roundToInt (db + scale.labelOffset);
        const float y = juce::jlimit (area.getY() - 2.0f, area.getBottom() - 9.0f, levelToY (db, area) - 6.0f);
        g.drawText ((label > 0 ? "+" : "") + juce::String (label), area.withY (y).withHeight (12.0f).withTrimmedRight (3.0f),
                    juce::Justification::centredRight);
    }
}

void LevelMeterComponent::drawLevelBar (juce::Graphics& g, Area area, float peak, float rms)
{
    g.setColour (ColourPalette::background());
    g.fillRect (area);

    // Peak as a pale bar, RMS solid in front of it
    const bool hasRms = rms > Constants::kMeterMinDB;
    g.setColour ((settings.unityGain ? ColourPalette::meterYellow() : hasRms ? ColourPalette::outputLevel() : ColourPalette::inputLevel())
                     .withAlpha (hasRms ? 0.4f : 0.8f));
    g.fillRect (area.withTop (levelToY (peak, area)));
    if (hasRms)
    {
        g.setColour (levelColour (rms));
        g.fillRect (area.withTop (levelToY (rms, area)));
    }
}

void LevelMeterComponent::drawOutputs (juce::Graphics& g, Area area, bool named)
{
    const float width = area.getWidth() / (float) std::max (1, frame.numChannels);
    const float ceilingY = levelToY (settings.ceiling, area);
    for (int ch = 0; ch < frame.numChannels; ++ch)
    {
        const auto c = (size_t) ch;
        const auto bar = Area (area.getX() + width * (float) ch, area.getY(), width, area.getHeight()).withTrimmedRight (1.0f);
        drawLevelBar (g, bar, frame.outputMeter[c], frame.outputRms[c]);

        const float hold = peakHold[c].getHold();
        if (hold > Constants::kMeterMinDB + 1.0f)
        {
            g.setColour (ColourPalette::textBright());
            g.fillRect (bar.withY (levelToY (hold, bar)).withHeight (1.0f));
        }

        const float peak = settings.truePeak ? frame.outputTruePeak[c] : frame.outputPeak[c];
        if (peak > settings.ceiling + 0.05f)        // went over: mark it
        {
            g.setColour (ColourPalette::truePeakMarker());
            g.fillRect (bar.withHeight (3.0f));
        }
        if (named)
        {
            const auto type = (juce::AudioChannelSet::ChannelType) frame.channelType[c];
            g.setFont (pfs::Fonts::getBody (7.0f));
            g.setColour (ColourPalette::axisText());
            g.drawText (juce::AudioChannelSet::getAbbreviatedChannelTypeName (type),
                        bar.withY (bar.getY() - 13.0f).withHeight (12.0f).expanded (2.0f, 0.0f), juce::Justification::centred, false);
        }
    }
    g.setColour (ColourPalette::ceilingLine().withAlpha (0.7f));
    g.fillRect (area.withY (ceilingY - 0.5f).withHeight (1.0f));
}

void LevelMeterComponent::drawReduction (juce::Graphics& g, Area area)
{
    area = area.withTrimmedRight (1.0f);
    g.setColour (ColourPalette::background());
    g.fillRect (area);
    g.setColour (ColourPalette::gainReduction().withAlpha (0.75f));
    g.fillRect (area.withBottom (levelToY (frame.grMeter, area)));
    if (frame.peakGR < -0.05f)
    {
        g.setColour (ColourPalette::grPeakLabel());
        g.fillRect (area.withY (levelToY (frame.peakGR, area) - 0.5f).withHeight (1.0f));
    }
}

float LevelMeterComponent::currentLoudness() const
{
    return settings.loudnessTime == 0 ? frame.momentaryLUFS : settings.loudnessTime == 1 ? frame.shortTermLUFS : frame.integratedLUFS;
}

juce::String LevelMeterComponent::loudnessText (float lufs) const
{
    if (lufs <= LoudnessTargets::kNoReading)
        return "---";
    if (! settings.relative)
        return pfs::ValueText::fixed (lufs, 1);
    const auto text = pfs::ValueText::fixed (lufs - settings.target, 1);
    return (text.startsWithChar ('-') || text == "0.0" ? "" : "+") + text;
}

void LevelMeterComponent::drawLoudnessNumbers (juce::Graphics& g, Area area)
{
    const auto status = LoudnessTargets::status (currentLoudness(), settings.target);
    g.setColour (status == LoudnessTargets::Status::onTarget ? ColourPalette::meterGreen()
                 : status == LoudnessTargets::Status::above  ? ColourPalette::meterRed()
                                                             : ColourPalette::textBright());
    g.setFont (pfs::Fonts::getMono (25.0f));
    g.drawText (loudnessText (currentLoudness()), area.removeFromTop (32.0f), juce::Justification::centred);

    g.setFont (pfs::Fonts::getBody (9.0f));
    g.setColour (ColourPalette::axisText());
    static constexpr const char* names[] = { "Momentary", "Short Term", "Integrated" };
    g.drawText (names[juce::jlimit (0, 2, settings.loudnessTime)] + juce::String (settings.relative ? " LU" : " LUFS"),
                area.removeFromTop (13.0f), juce::Justification::centred);

    const auto extra = settings.loudnessTime == 2 ? "Range " + pfs::ValueText::fixed (frame.lra, 1) + " LU"
                                                  : "Max " + loudnessText (settings.loudnessTime == 0 ? frame.momentaryMax : frame.shortTermMax);
    g.setColour (ColourPalette::textBright().withAlpha (0.8f));
    g.drawText (extra, area.removeFromTop (13.0f), juce::Justification::centred);
}

void LevelMeterComponent::drawLoudnessMeter (juce::Graphics& g, Area area)
{
    // EBU +9: from 18 LU below the target to 9 above; +18: twice that
    const auto labels = area.removeFromLeft (20.0f);
    const float above = settings.loudnessRange, below = 2.0f * above;
    auto toY = [&] (float lu) { return area.getY() + area.getHeight() * juce::jlimit (0.0f, 1.0f, (above - lu) / (above + below)); };

    g.setColour (ColourPalette::background());
    g.fillRect (area);

    const float now = currentLoudness();
    if (now > LoudnessTargets::kNoReading)
    {
        const float lu = now - settings.target;
        const auto bar = area.withTop (toY (lu));
        g.setColour (ColourPalette::loudnessTarget().withAlpha (0.8f));
        g.fillRect (bar.withTop (std::max (bar.getY(), toY (-LoudnessTargets::kOnTargetLU))));
        g.setColour (ColourPalette::meterGreen());
        if (lu > -LoudnessTargets::kOnTargetLU)
            g.fillRect (bar.withTop (std::max (bar.getY(), toY (LoudnessTargets::kOnTargetLU))).withBottom (toY (-LoudnessTargets::kOnTargetLU)));
        g.setColour (ColourPalette::gainReduction());
        if (lu > LoudnessTargets::kOnTargetLU)
            g.fillRect (bar.withBottom (toY (LoudnessTargets::kOnTargetLU)));
    }

    const float maximum = settings.loudnessTime == 0 ? frame.momentaryMax : settings.loudnessTime == 1 ? frame.shortTermMax : -100.0f;
    if (maximum > LoudnessTargets::kNoReading)
    {
        g.setColour (ColourPalette::textBright());
        g.fillRect (area.withY (toY (maximum - settings.target) - 0.5f).withHeight (1.0f));
    }

    g.setFont (pfs::Fonts::getBody (8.0f));
    for (float lu = above; lu >= -below; lu -= above / 3.0f)
    {
        const float y = toY (lu);
        const bool isTarget = std::abs (lu) < 0.01f;
        g.setColour (isTarget ? ColourPalette::textBright() : ColourPalette::gridLineStrong());
        g.fillRect (area.withY (y - 0.5f).withHeight (1.0f));
        const int label = juce::roundToInt (settings.relative ? lu : lu + settings.target);
        g.setColour (isTarget ? ColourPalette::textBright() : ColourPalette::axisText());
        g.drawText ((settings.relative && label > 0 ? "+" : "") + juce::String (label),
                    labels.withY (juce::jlimit (labels.getY() - 2.0f, labels.getBottom() - 9.0f, y - 6.0f)).withHeight (12.0f).withTrimmedRight (3.0f),
                    juce::Justification::centredRight);
    }
}
