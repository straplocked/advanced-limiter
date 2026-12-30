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

#include "PluginEditor.h"
#include "metering/MeterScales.h"
#include "utils/Constants.h"
#include "ui/LookAndFeel/ColourPalette.h"
#include "parameters/ParameterIDs.h"

namespace
{
    constexpr int kMinWidth = 946, kMinHeight = 545, kMaxWidth = 3840, kMaxHeight = 2160;
    constexpr int kCompactHeight = Constants::kHeaderHeight + CompactMeters::kHeight + Constants::kBottomStripHeight;
}

AdvancedLimiterEditor::AdvancedLimiterEditor (AdvancedLimiterProcessor& p)
    : ScaledEditor (p),
      processorRef (p),
      headerToolbar (p),
      limiterDisplay (p.getLimiterEngine().getMeterData()),
      loudnessPanel (p.getLimiterEngine().getMeterData()),
      inputGainStrip (p.getAPVTS(), p.getMIDILearnManager()),
      controlStrip (p.getAPVTS(), p.getMIDILearnManager()),
      presetBrowser (p.getPresetManager()),
      compactAttachment (*p.getAPVTS().getParameter (ParamIDs::kCompactMode), [this] (float value) { setCompact (value >= 0.5f); })
{
    // Read first: laying out writes the size back
    const auto saved = p.getEditorSize();
    setLookAndFeel (&lookAndFeel);

    content.addAndMakeVisible (headerToolbar);
    content.addAndMakeVisible (limiterDisplay);
    content.addAndMakeVisible (levelMeter);
    content.addChildComponent (compactMeters);
    content.addAndMakeVisible (loudnessPanel);
    content.addAndMakeVisible (inputGainStrip);
    content.addAndMakeVisible (controlStrip);
    content.addChildComponent (presetBrowser);      // hidden initially
    content.addAndMakeVisible (helpOverlay);        // always on top

    Knob::linkInReverse (inputGainStrip.getGainControl(), controlStrip.getOutputControl());

    headerToolbar.onPresetNameClicked = [this]
    {
        if (compact)
            compactAttachment.setValueAsCompleteGesture (0.0f);     // the browser needs the room
        presetBrowser.setVisible (! presetBrowser.isVisible());
    };
    onPresetFiles = [this] (const juce::StringArray& files)
    {
        if (! presetBrowser.isVisible())
            headerToolbar.onPresetNameClicked();
        presetBrowser.importFiles (files);
    };
    headerToolbar.onViewClicked = [this] (juce::Component& button) { showViewMenu (button); };

    auto& meterData = p.getLimiterEngine().getMeterData();
    loudnessPanel.onResetClicked = [&meterData]
    {
        meterData.resetLoudness();
        meterData.resetStatistics();
    };
    levelMeter.onPeakReset = [&meterData] { meterData.resetPeaks(); };
    levelMeter.onPeakTypeClicked = [this] { toggleParameter (ParamIDs::kTruePeakMeter); };
    limiterDisplay.onMeterFrame = [this] (const LimiterMeterFrame& frame)
    {
        levelMeter.setFrame (frame);
        compactMeters.setFrame (frame, juce::roundToInt (read (ParamIDs::kMeterScale)), read (ParamIDs::kOutputLevel));
    };
    loudnessPanel.attachToParameters (p.getAPVTS());

    timerCallback();
    startTimerHz (Constants::kUITimerHz);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    updateSizeLimits();
    fullHeight = saved.y > 0 ? juce::jlimit (kMinHeight, kMaxHeight, saved.y) : Constants::kDefaultEditorHeight;
    setContentSize (saved.x > 0 ? juce::jlimit (kMinWidth, kMaxWidth, saved.x) : Constants::kDefaultEditorWidth, fullHeight);
    compactAttachment.sendInitialUpdate();
    addAllPlugins (p.getTrackLink(), ColourPalette::clashColours(), headerToolbar.getAllButton(), headerToolbar, helpOverlay);
}

AdvancedLimiterEditor::~AdvancedLimiterEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

float AdvancedLimiterEditor::read (const char* parameterID) const
{
    return processorRef.getAPVTS().getRawParameterValue (parameterID)->load();
}

void AdvancedLimiterEditor::toggleParameter (const char* parameterID)
{
    auto* p = processorRef.getAPVTS().getParameter (parameterID);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->getValue() >= 0.5f ? 0.0f : 1.0f);
    p->endChangeGesture();
}

// Parameters may change on the audio thread, so the views ask for them
void AdvancedLimiterEditor::timerCallback()
{
    const int target = juce::roundToInt (read (ParamIDs::kLoudnessTarget));
    const bool hasTarget = LoudnessTargets::isActive (target);

    LevelMeterComponent::Settings settings;
    settings.ceiling = read (ParamIDs::kOutputLevel);
    settings.truePeak = read (ParamIDs::kTruePeakMeter) >= 0.5f;
    settings.unityGain = read (ParamIDs::kUnityGain) >= 0.5f;
    settings.loudnessTime = juce::roundToInt (read (ParamIDs::kLoudnessTime));
    settings.loudnessRange = read (ParamIDs::kLoudnessScale) >= 0.5f ? 18.0f : 9.0f;
    settings.relative = read (ParamIDs::kLoudnessRelative) >= 0.5f;
    settings.target = LoudnessTargets::lufs (hasTarget ? target : 1, read (ParamIDs::kLoudnessCustom));      // off: EBU's -23
    levelMeter.setSettings (settings);
    limiterDisplay.setCeiling (settings.ceiling);
    limiterDisplay.setLoudness (settings.loudnessTime, hasTarget, settings.target);

    const int scale = juce::roundToInt (read (ParamIDs::kMeterScale));
    limiterDisplay.setMeterScale (scale);
    levelMeter.setMeterScale (scale);
    limiterDisplay.setDisplayMode (juce::roundToInt (read (ParamIDs::kDisplayMode)));
    controlStrip.setSurround (processorRef.getNumMainChannels() > 2);
}

void AdvancedLimiterEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (ColourPalette::background());
}

void AdvancedLimiterEditor::updateSizeLimits()
{
    if (compact)
        setContentLimits (kMinWidth, kCompactHeight, kMaxWidth, kCompactHeight);
    else
        setContentLimits (kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
}

void AdvancedLimiterEditor::setCompact (bool shouldBeCompact)
{
    if (compact == shouldBeCompact)
        return;
    if (shouldBeCompact)
        fullHeight = getChosenSize().y;
    compact = shouldBeCompact;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &limiterDisplay, &levelMeter, &loudnessPanel })
        c->setVisible (! compact);
    compactMeters.setVisible (compact);
    presetBrowser.setVisible (false);

    updateSizeLimits();
    setContentSize (getChosenSize().x, compact ? kCompactHeight : fullHeight);
    layoutContent();
}

void AdvancedLimiterEditor::sizePicked (int width, int height)
{
    if (compact)
        compactAttachment.setValueAsCompleteGesture (0.0f);
    setContentSize (width, height);
}

void AdvancedLimiterEditor::showViewMenu (juce::Component& button)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addItem ("Mini view", true, compact, [this] { toggleParameter (ParamIDs::kCompactMode); });
    addViewItems (menu, { { "Small", kMinWidth, 600 },
                          { "Medium", Constants::kDefaultEditorWidth, Constants::kDefaultEditorHeight },
                          { "Large", 1400, 920 } });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button).withDeletionCheck (*this));
}

bool AdvancedLimiterEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z'))
        return mods.isShiftDown() ? processorRef.getUndoManager().redo() : processorRef.getUndoManager().undo();
    return false;
}

void AdvancedLimiterEditor::layoutContent()
{
    auto bounds = content.getLocalBounds();
    headerToolbar.setBounds (bounds.removeFromTop (Constants::kHeaderHeight));
    controlStrip.setBounds (bounds.removeFromBottom (Constants::kBottomStripHeight));

    if (compact)
    {
        // The gain fader lies in a row with the meters, so it gives way to them
        inputGainStrip.setVisible (false);
        compactMeters.setBounds (bounds);
    }
    else
    {
        inputGainStrip.setVisible (true);
        levelMeter.setBounds (bounds.removeFromRight (Constants::kMeterWidth));
        inputGainStrip.setBounds (bounds.removeFromLeft (Constants::kInputGainStripWidth));
        limiterDisplay.setBounds (bounds);
        presetBrowser.setBounds (bounds.withLeft (bounds.getRight() - 385));
        loudnessPanel.setBounds (bounds.removeFromBottom (Constants::kLoudnessPanelHeight));
    }
    processorRef.setEditorSize (getChosenSize().x, compact ? fullHeight : getChosenSize().y);

    helpOverlay.setBounds (content.getLocalBounds());
    helpOverlay.toFront (false);
}
