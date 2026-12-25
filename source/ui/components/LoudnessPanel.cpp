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

#include "LoudnessPanel.h"
#include "../../parameters/ParameterIDs.h"
#include "../../metering/MeterScales.h"
#include "../../utils/Constants.h"
#include <cmath>
#include <pfs_core/pfs_core.h>

LoudnessPanel::LoudnessPanel (LevelMeterData& md)
    : meterData (md)
{
    setComponentID ("loudness.target");
    resetButton.setComponentID ("loudness.reset");
    resetButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    resetButton.setColour (juce::TextButton::textColourOffId, ColourPalette::textDim());
    resetButton.onClick = [this] { if (onResetClicked) onResetClicked(); };
    addAndMakeVisible (resetButton);

    pauseButton.setComponentID ("loudness.pause");
    pauseButton.setClickingTogglesState (true);
    pauseButton.setToggleState (meterData.isLoudnessPaused(), juce::dontSendNotification);
    pauseButton.setColour (juce::TextButton::buttonOnColourId, ColourPalette::loudnessTarget().withAlpha (0.4f));
    pauseButton.setColour (juce::TextButton::textColourOffId, ColourPalette::textDim());
    pauseButton.onClick = [this] { meterData.setLoudnessPaused (pauseButton.getToggleState()); };
    addAndMakeVisible (pauseButton);

    startTimerHz (10);
}

LoudnessPanel::~LoudnessPanel()
{
    stopTimer();
}

void LoudnessPanel::timerCallback()
{
    // Read from the cached frame (LimiterDisplay is the sole TripleBuffer consumer)
    const auto& frame = meterData.getLatestFrame();
    momentary = frame.momentaryLUFS;
    shortTerm = frame.shortTermLUFS;
    integrated = frame.integratedLUFS;
    lra = frame.lra;
    peakGR = frame.peakGR;
    avgGR = frame.avgGR;
    clipCount = frame.clipCount;
    truePeakMax = std::max (frame.truePeakL, frame.truePeakR);
    if (rawTarget != nullptr)
        loudnessTarget = (int) rawTarget->load();
    if (rawCeiling != nullptr)
        ceilingDb = rawCeiling->load();
    if (rawCustom != nullptr)
        customTarget = rawCustom->load();
    if (isVisible())
        repaint();
}

void LoudnessPanel::attachToParameters (juce::AudioProcessorValueTreeState& apvts)
{
    parameters = &apvts;
    targetParam = apvts.getParameter (ParamIDs::kLoudnessTarget);
    rawCustom = apvts.getRawParameterValue (ParamIDs::kLoudnessCustom);
    customTarget = rawCustom->load();
    rawTarget = apvts.getRawParameterValue (ParamIDs::kLoudnessTarget);
    rawCeiling = apvts.getRawParameterValue (ParamIDs::kOutputLevel);
    if (rawTarget != nullptr)
        loudnessTarget = (int) rawTarget->load();
    if (rawCeiling != nullptr)
        ceilingDb = rawCeiling->load();
}

void LoudnessPanel::mouseMove (const juce::MouseEvent& e)
{
    const bool overTarget = targetArea.contains (e.position);
    setMouseCursor (overTarget ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void LoudnessPanel::mouseUp (const juce::MouseEvent& e)
{
    if (targetArea.contains (e.position) && e.mouseWasClicked())
        showTargetMenu();
}

void LoudnessPanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (targetArea.contains (e.position) && loudnessTarget == LoudnessTargets::kCustom && wheel.deltaY != 0.0f)
        setParameter (ParamIDs::kLoudnessCustom, customTarget + (wheel.deltaY > 0.0f ? 0.5f : -0.5f));
}

namespace
{
    // Menu item numbers
    enum { firstTarget = 1, setCustom = 20, firstTime = 30, firstScale = 40, relativeReadings = 50, autoReset, openMeter };
}

void LoudnessPanel::setParameter (const char* id, float value)
{
    if (parameters == nullptr)
        return;
    auto* p = parameters->getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (value));
    p->endChangeGesture();
}

int LoudnessPanel::readChoice (const char* id) const
{
    return parameters != nullptr ? juce::roundToInt (parameters->getRawParameterValue (id)->load()) : 0;
}

juce::PopupMenu LoudnessPanel::createMenu() const
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Loudness target");
    for (int i = 0; i < LoudnessTargets::kNumPresets; ++i)
    {
        const auto& p = LoudnessTargets::get (i);
        juce::String text (p.name);
        if (i == LoudnessTargets::kCustom)
            text << ": " << pfs::ValueText::fixed (customTarget, 1) << " LUFS";
        else if (LoudnessTargets::isActive (i))
            text << "   max " << juce::String (p.maxTruePeakDb, p.maxTruePeakDb > -1.0f ? 1 : 0) << " dBTP";
        menu.addItem (firstTarget + i, text, true, i == loudnessTarget);
    }
    menu.addItem (setCustom, "Set custom target...");
    menu.addSeparator();

    juce::PopupMenu time, scale;
    const auto times = ParamIDs::getLoudnessTimeNames();
    for (int i = 0; i < times.size(); ++i)
        time.addItem (firstTime + i, times[i], true, i == readChoice (ParamIDs::kLoudnessTime));
    const auto scales = ParamIDs::getLoudnessScaleNames();
    for (int i = 0; i < scales.size(); ++i)
        scale.addItem (firstScale + i, scales[i], true, i == readChoice (ParamIDs::kLoudnessScale));
    menu.addSubMenu ("Time scale", time);
    menu.addSubMenu ("Meter range", scale);
    menu.addItem (relativeReadings, "Show LU from the target", true, readChoice (ParamIDs::kLoudnessRelative) != 0);
    menu.addItem (autoReset, "Restart when playback starts", true, readChoice (ParamIDs::kLoudnessAutoReset) != 0);
    menu.addSeparator();
    menu.addItem (openMeter, "Large loudness meter", true, readChoice (ParamIDs::kMeterScale) == MeterScales::kLoudness);
    return menu;
}

void LoudnessPanel::applyMenuResult (int result)
{
    if (result >= firstTarget && result < firstTarget + LoudnessTargets::kNumPresets)
    {
        setParameter (ParamIDs::kLoudnessTarget, (float) (result - firstTarget));
        setLoudnessTarget (result - firstTarget);
    }
    else if (result == setCustom)                           askForCustomTarget();
    else if (result >= firstTime && result < firstTime + 3)   setParameter (ParamIDs::kLoudnessTime, (float) (result - firstTime));
    else if (result >= firstScale && result < firstScale + 2) setParameter (ParamIDs::kLoudnessScale, (float) (result - firstScale));
    else if (result == relativeReadings) setParameter (ParamIDs::kLoudnessRelative, 1.0f - (float) readChoice (ParamIDs::kLoudnessRelative));
    else if (result == autoReset)        setParameter (ParamIDs::kLoudnessAutoReset, 1.0f - (float) readChoice (ParamIDs::kLoudnessAutoReset));
    else if (result == openMeter)
        setParameter (ParamIDs::kMeterScale, (float) (readChoice (ParamIDs::kMeterScale) == MeterScales::kLoudness ? Constants::kDefaultMeterScaleIndex
                                                                                                                  : MeterScales::kLoudness));
}

void LoudnessPanel::showTargetMenu()
{
    if (targetParam == nullptr)
        return;

    juce::Component::SafePointer<LoudnessPanel> safeThis (this);
    createMenu().showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (targetArea.toNearestInt())),
                                [safeThis] (int result)
                                {
                                    if (safeThis != nullptr)
                                        safeThis->applyMenuResult (result);
                                });
}

void LoudnessPanel::askForCustomTarget()
{
    auto* window = new juce::AlertWindow ("Custom loudness target", "Integrated loudness in LUFS, from -36 to -5:", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("lufs", pfs::ValueText::fixed (customTarget, 1));
    window->addButton ("Set", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<LoudnessPanel> safeThis (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, window] (int result)
    {
        const auto text = window->getTextEditorContents ("lufs").replaceCharacter (',', '.').retainCharacters ("-0123456789.");
        if (result == 1 && safeThis != nullptr && text.containsAnyOf ("0123456789"))
        {
            // "14" means -14
            safeThis->setParameter (ParamIDs::kLoudnessCustom, -std::abs (text.getFloatValue()));
            safeThis->applyMenuResult (firstTarget + LoudnessTargets::kCustom);
        }
    }), true);
}

void LoudnessPanel::setLoudnessTarget (int target)
{
    loudnessTarget = target;
    repaint();
}

void LoudnessPanel::setLoudnessValues (float m, float s, float i, float range)
{
    momentary = m;
    shortTerm = s;
    integrated = i;
    lra = range;
}

void LoudnessPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Semi-transparent background
    g.setColour (ColourPalette::controlBar().withAlpha (0.85f));
    g.fillRect (bounds);

    // Top bevel
    g.setColour (ColourPalette::bevelLight().withAlpha (0.5f));
    g.drawLine (bounds.getX(), bounds.getY(), bounds.getRight(), bounds.getY(), 0.5f);

    // Loudness readout
    float xPos = 11.0f;
    float textH = bounds.getHeight();

    auto drawLoudnessValue = [&] (const juce::String& label, float value,
                                   const juce::Colour& labelColour, bool isLUFS)
    {
        g.setFont (pfs::Fonts::getBody (10.0f));
        g.setColour (labelColour);
        g.drawText (label, xPos, 0.0f, 22.0f, textH, juce::Justification::centredLeft);
        xPos += 22.0f;

        g.setFont (pfs::Fonts::getBold (11.0f));
        g.setColour (ColourPalette::textBright());

        juce::String valStr;
        if (value <= -99.0f)
            valStr = "---";
        else
            valStr = pfs::ValueText::fixed (value, 1) + (isLUFS ? "" : " LU");

        g.drawText (valStr, xPos, 0.0f, 55.0f, textH, juce::Justification::centredLeft);
        xPos += 62.0f;
    };

    drawLoudnessValue ("M:", momentary, ColourPalette::outputLevel(), true);
    drawLoudnessValue ("S:", shortTerm, ColourPalette::loudnessTarget(), true);
    drawLoudnessValue ("I:", integrated, ColourPalette::gainReduction(), true);

    // LRA
    g.setFont (pfs::Fonts::getBody (10.0f));
    g.setColour (ColourPalette::axisText());
    g.drawText ("LRA:", xPos, 0.0f, 33.0f, textH, juce::Justification::centredLeft);
    xPos += 33.0f;

    g.setFont (pfs::Fonts::getBold (11.0f));
    g.setColour (ColourPalette::textBright());
    juce::String lraStr = (lra > 0.01f) ? pfs::ValueText::fixed (lra, 1) : "---";
    g.drawText (lraStr, xPos, 0.0f, 44.0f, textH, juce::Justification::centredLeft);
    xPos += 51.0f;

    // GR Statistics
    {
        // Separator
        g.setColour (ColourPalette::bevelLight().withAlpha (0.3f));
        g.drawLine (xPos + 2.0f, 6.0f, xPos + 2.0f, textH - 6.0f, 0.5f);
        xPos += 8.0f;

        // "GR:" label
        g.setFont (pfs::Fonts::getBody (10.0f));
        g.setColour (ColourPalette::gainReduction());
        g.drawText ("GR:", xPos, 0.0f, 24.0f, textH, juce::Justification::centredLeft);
        xPos += 24.0f;

        // Average GR value
        g.setFont (pfs::Fonts::getBold (11.0f));
        g.setColour (ColourPalette::textBright());
        juce::String avgStr = (avgGR < -0.05f)
            ? pfs::ValueText::fixed (avgGR, 1)
            : "0.0";
        g.drawText (avgStr, xPos, 0.0f, 38.0f, textH, juce::Justification::centredLeft);
        xPos += 38.0f;

        // "pk" label
        g.setFont (pfs::Fonts::getBody (9.0f));
        g.setColour (ColourPalette::grPeakLabel());
        g.drawText ("pk", xPos, 0.0f, 16.0f, textH, juce::Justification::centredLeft);
        xPos += 16.0f;

        // Peak GR value
        g.setFont (pfs::Fonts::getBold (11.0f));
        g.setColour (ColourPalette::textBright());
        juce::String pkStr = (peakGR < -0.05f)
            ? pfs::ValueText::fixed (peakGR, 1)
            : "0.0";
        g.drawText (pkStr, xPos, 0.0f, 38.0f, textH, juce::Justification::centredLeft);
        xPos += 42.0f;

        // Clip counter
        g.setFont (pfs::Fonts::getBody (10.0f));
        g.setColour (clipCount > 0 ? ColourPalette::meterRed() : ColourPalette::axisText());
        juce::String clipStr = "Clip:" + juce::String (clipCount);
        g.drawText (clipStr, xPos, 0.0f, 60.0f, textH, juce::Justification::centredLeft);
        xPos += 60.0f;
    }

    // True-peak maximum since the last reset (BS.1770-4 meter, both channels)
    {
        g.setFont (pfs::Fonts::getBody (10.0f));
        g.setColour (ColourPalette::truePeakMarker());
        g.drawText ("TP:", xPos, 0.0f, 20.0f, textH, juce::Justification::centredLeft);
        xPos += 20.0f;

        g.setFont (pfs::Fonts::getBold (11.0f));
        g.setColour (truePeakMax > ceilingDb + 0.05f ? ColourPalette::meterRed() : ColourPalette::textBright());
        g.drawText (truePeakMax > -99.0f ? pfs::ValueText::fixed (truePeakMax, 1) : juce::String ("---"),
                    xPos, 0.0f, 40.0f, textH, juce::Justification::centredLeft);
        xPos += 44.0f;
    }

    // Loudness target: clickable label, bar with target marker, gain to target
    {
        const float right = bounds.getRight() - 70.0f;   // hold and reset
        const bool active = LoudnessTargets::isActive (loudnessTarget);
        const auto& preset = LoudnessTargets::get (loudnessTarget);
        const float targetLufs = LoudnessTargets::lufs (loudnessTarget, customTarget);

        g.setColour (ColourPalette::bevelLight().withAlpha (0.3f));
        g.drawLine (xPos + 2.0f, 6.0f, xPos + 2.0f, textH - 6.0f, 0.5f);
        xPos += 8.0f;

        constexpr float labelW = 86.0f;
        constexpr float gainW = 64.0f;
        targetArea = { xPos, 4.0f, std::min (labelW, std::max (0.0f, right - xPos)), textH - 8.0f };

        g.setColour (ColourPalette::bevelLight().withAlpha (0.25f));
        g.drawRoundedRectangle (targetArea.reduced (0.5f), 3.0f, 0.75f);

        const bool specWarning = LoudnessTargets::ceilingExceedsSpec (loudnessTarget, ceilingDb);
        g.setFont (pfs::Fonts::getBody (9.5f));
        g.setColour (specWarning ? ColourPalette::grPeakLabel() : ColourPalette::loudnessTarget());
        const juce::String label = active ? pfs::ValueText::fixed (targetLufs, loudnessTarget == LoudnessTargets::kCustom ? 1 : 0) + " " + preset.shortName
                                          : juce::String ("Target: Off");
        // "!" when the ceiling is above the spec's true-peak maximum
        g.drawFittedText (label + (specWarning ? " !" : "") + juce::String (juce::CharPointer_UTF8 (" \xe2\x96\xbe")),
                          targetArea.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        xPos += labelW + 6.0f;

        if (active)
        {
            const auto statusNow = LoudnessTargets::status (integrated, targetLufs);
            const juce::Colour statusColour = statusNow == LoudnessTargets::Status::onTarget ? ColourPalette::meterGreen()
                                            : statusNow == LoudnessTargets::Status::above    ? ColourPalette::meterRed()
                                                                                             : ColourPalette::loudnessTarget();

            // Bar: target - 12 LU .. target + 6 LU, short-term fill, integrated tick
            const float barW = std::min (96.0f, right - xPos - gainW);
            if (barW >= 40.0f)
            {
                const float lo = targetLufs - 12.0f, hi = targetLufs + 6.0f;
                auto toX = [&] (float lufs) { return xPos + barW * std::clamp ((lufs - lo) / (hi - lo), 0.0f, 1.0f); };
                const juce::Rectangle<float> bar (xPos, textH * 0.5f - 4.0f, barW, 8.0f);

                g.setColour (ColourPalette::curveArea());
                g.fillRoundedRectangle (bar, 2.0f);
                if (shortTerm > LoudnessTargets::kNoReading)
                {
                    g.setColour (statusColour.withAlpha (0.55f));
                    g.fillRoundedRectangle (bar.withRight (toX (shortTerm)), 2.0f);
                }
                if (integrated > LoudnessTargets::kNoReading)
                {
                    g.setColour (ColourPalette::gainReduction());
                    g.fillRect (toX (integrated) - 1.0f, bar.getY() - 1.0f, 2.0f, bar.getHeight() + 2.0f);
                }
                // Target marker: line plus a small triangle above it
                const float tx = toX (targetLufs);
                g.setColour (ColourPalette::textBright());
                g.drawLine (tx, bar.getY() - 2.0f, tx, bar.getBottom() + 2.0f, 1.0f);
                juce::Path tri;
                tri.addTriangle (tx - 3.0f, bar.getY() - 6.0f, tx + 3.0f, bar.getY() - 6.0f, tx, bar.getY() - 2.0f);
                g.fillPath (tri);
                xPos += barW + 6.0f;
            }

            // Gain to target (input gain change that reaches the integrated target)
            const auto est = LoudnessTargets::gainToTarget (integrated, targetLufs, avgGR);
            juce::String gainStr ("---");
            if (est.valid)
                gainStr = juce::String (! est.atLeast ? "" : est.gainDb < 0.0f ? "<=" : ">=") + (est.gainDb >= 0.0f ? "+" : "")
                          + pfs::ValueText::fixed (est.gainDb, 1) + " dB";
            g.setFont (pfs::Fonts::getBold (10.5f));
            g.setColour (est.valid ? statusColour : ColourPalette::axisText());
            g.drawFittedText (gainStr, juce::Rectangle<float> (xPos, 0.0f, std::max (0.0f, right - xPos), textH).toNearestInt(),
                              juce::Justification::centredLeft, 1, 0.8f);
        }
    }
}

void LoudnessPanel::resized()
{
    auto bounds = getLocalBounds();
    int btnW = 31;
    resetButton.setBounds (bounds.removeFromRight (btnW).reduced (2, 4));
    pauseButton.setBounds (bounds.removeFromRight (37).reduced (2, 4));
}
