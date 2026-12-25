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

#include "BottomControlStrip.h"
#include "../../parameters/ParameterIDs.h"
#include <pfs_core/pfs_core.h>

namespace
{
    LabelledKnob::Format decimals (int places, const char* unit)
    {
        return [places, unit] (double v) { return pfs::ValueText::fixed (v, places) + unit; };
    }
}

BottomControlStrip::BottomControlStrip (juce::AudioProcessorValueTreeState& state, MIDILearnManager& midi)
    : apvts (state), midiLearn (midi),
      lookahead     ("Lookahead", decimals (2, " ms")),
      attack        ("Attack", decimals (2, " ms")),
      release       ("Release", decimals (0, " ms")),
      transientLink ("Trans Link", decimals (0, "%")),
      releaseLink   ("Rel Link", decimals (0, "%")),
      transientAll  ("Trans All", decimals (0, "%")),
      releaseAll    ("Rel All", decimals (0, "%")),
      outputLevel   ("Output", decimals (1, " dB"))
{
    setup (style, ParamIDs::kLimiterStyle, "Style", ParamIDs::getStyleNames(), "controls.style");
    setup (lookahead, ParamIDs::kLookahead, "controls.lookahead");
    setup (attack, ParamIDs::kAttack, "controls.attack");
    setup (release, ParamIDs::kRelease, "controls.release");
    setup (transientLink, ParamIDs::kTransientLink, "controls.transientLink");
    setup (releaseLink, ParamIDs::kReleaseLink, "controls.releaseLink");
    setup (transientAll, ParamIDs::kTransientLinkAll, "controls.transientAll");
    setup (releaseAll, ParamIDs::kReleaseLinkAll, "controls.releaseAll");
    setup (linkCentre, ParamIDs::kLinkCentre, "controls.linkCentre");
    setup (linkLFE, ParamIDs::kLinkLFE, "controls.linkLFE");
    setup (outputLevel, ParamIDs::kOutputLevel, "bottom.outputLevel");
    setup (displayMode, ParamIDs::kDisplayMode, "Display", ParamIDs::getDisplayModeNames(), "controls.displayMode");

    setup (truePeak, ParamIDs::kTruePeak, "bottom.truePeak");
    setup (dcFilter, ParamIDs::kDCFilter, "bottom.dcFilter");
    setup (unityGain, ParamIDs::kUnityGain, "bottom.unityGain");
    setup (audition, ParamIDs::kAudition, "bottom.audition");
    setup (sidechain, ParamIDs::kSCExternal, "bottom.scExternal");
    setup (midSide, ParamIDs::kChannelMode, "bottom.midSide");
    setup (dither, ParamIDs::kDitherOn, "bottom.dither");
    setup (ditherBits, ParamIDs::kDitherBits, "Bits", ParamIDs::getDitherBitNames(), "bottom.ditherBits");
    setup (noiseShape, ParamIDs::kNoiseShape, "Shape", ParamIDs::getNoiseShapeNames(), "bottom.noiseShape");
    setup (oversampling, ParamIDs::kOversample, "OS", ParamIDs::getOversamplingNames(), "bottom.oversample");
    setup (meterScale, ParamIDs::kMeterScale, "Meter", ParamIDs::getMeterScaleNames(), "bottom.meterScale");

    surround = true;
    setSurround (false);
}

void BottomControlStrip::setup (LabelledKnob& knob, const char* parameterID, const juce::String& helpID)
{
    knob.attach (apvts, parameterID, midiLearn, helpID);
    addAndMakeVisible (knob);
}

void BottomControlStrip::setup (Choice& choice, const char* parameterID, const juce::String& text,
                                const juce::StringArray& items, const juce::String& helpID)
{
    choice.box.addItemList (items, 1);
    choice.box.setJustificationType (juce::Justification::centred);
    choice.box.setComponentID (helpID);
    addAndMakeVisible (choice.box);

    choice.label.setText (text, juce::dontSendNotification);
    choice.label.setJustificationType (juce::Justification::centredRight);
    choice.label.setFont (pfs::Fonts::getBody (11.0f));
    choice.label.setColour (juce::Label::textColourId, ColourPalette::textDim());
    addAndMakeVisible (choice.label);

    choice.attachment = std::make_unique<APVTS::ComboBoxAttachment> (apvts, parameterID, choice.box);
}

void BottomControlStrip::setup (Toggle& toggle, const char* parameterID, const juce::String& helpID)
{
    auto& button = toggle.button;
    button.setComponentID (helpID);
    button.setClickingTogglesState (true);
    button.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    button.setColour (juce::TextButton::textColourOffId, ColourPalette::textDim());
    button.setColour (juce::TextButton::buttonOnColourId, ColourPalette::gainReduction().withAlpha (0.25f));
    button.setColour (juce::TextButton::textColourOnId, ColourPalette::textBright());
    addAndMakeVisible (button);
    toggle.attachment = std::make_unique<APVTS::ButtonAttachment> (apvts, parameterID, button);
}

void BottomControlStrip::setSurround (bool shouldShow)
{
    if (std::exchange (surround, shouldShow) == shouldShow)
        return;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &transientAll, &releaseAll, &linkCentre.button, &linkLFE.button })
        c->setVisible (surround);
    midSide.button.setVisible (! surround);     // stereo only
    resized();
}

void BottomControlStrip::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Panel gradient
    juce::ColourGradient grad (ColourPalette::panelTop(), 0, bounds.getY(),
                               ColourPalette::panelBottom(), 0, bounds.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (bounds);

    // Top bevel
    g.setColour (ColourPalette::bevelLight());
    g.drawLine (0.0f, bounds.getY() + 0.5f, bounds.getRight(), bounds.getY() + 0.5f, 1.0f);
    g.setColour (ColourPalette::bevelDark());
    g.drawLine (0.0f, bounds.getY() + 1.5f, bounds.getRight(), bounds.getY() + 1.5f, 1.0f);

    // Between the knobs and the bottom bar
    const float y = bounds.getBottom() - 38.0f;
    g.setColour (ColourPalette::gridLine().withAlpha (0.5f));
    g.drawLine (8.0f, y, bounds.getRight() - 8.0f, y, 0.5f);
}

void BottomControlStrip::resized()
{
    auto bounds = getLocalBounds();
    auto row2 = bounds.removeFromBottom (38).reduced (8, 2);
    auto row1 = bounds.reduced (8, 2);
    constexpr int comboHeight = 22, gap = 6;

    auto place = [] (juce::Component& c, juce::Rectangle<int> area, int height)
    {
        c.setBounds (area.withHeight (height).withCentre (area.getCentre()));
    };

    // Row 1: style, knobs in the middle, display mode
    place (style.label, row1.removeFromLeft (46), comboHeight);
    row1.removeFromLeft (4);
    place (style.box, row1.removeFromLeft (90), comboHeight);
    row1.removeFromLeft (8);
    place (displayMode.box, row1.removeFromRight (90), comboHeight);
    row1.removeFromRight (4);
    place (displayMode.label, row1.removeFromRight (50), comboHeight);
    row1.removeFromRight (4);

    std::vector<LabelledKnob*> knobs { &lookahead, &attack, &release, &transientLink, &releaseLink };
    if (surround)
        knobs.insert (knobs.end(), { &transientAll, &releaseAll });
    knobs.push_back (&outputLevel);

    const int buttonColumn = surround ? 44 : 0;
    const int knobWidth = juce::jmin (80, (row1.getWidth() - buttonColumn) / (int) knobs.size());
    auto knobRow = row1.withSizeKeepingCentre (knobWidth * (int) knobs.size() + buttonColumn, row1.getHeight());
    for (auto* knob : knobs)
    {
        if (surround && knob == &outputLevel)
        {
            auto column = knobRow.removeFromLeft (buttonColumn).withSizeKeepingCentre (38, 52);
            linkCentre.button.setBounds (column.removeFromTop (24));
            linkLFE.button.setBounds (column.removeFromBottom (24));
        }
        knob->setBounds (knobRow.removeFromLeft (knobWidth));
    }

    // Row 2: switches on the left, menus on the right
    auto left = row2.removeFromLeft (row2.getWidth() / 2);
    for (auto* toggle : { &truePeak, &dcFilter, &unityGain, &audition, &sidechain, &midSide })
    {
        place (toggle->button, left.removeFromLeft (36), 24);
        left.removeFromLeft (gap);
    }

    auto placeChoice = [&] (Choice& choice, int width)
    {
        place (choice.box, row2.removeFromRight (width), comboHeight);
        place (choice.label, row2.removeFromRight (40), comboHeight);
        row2.removeFromRight (gap);
    };
    placeChoice (meterScale, 66);
    placeChoice (oversampling, 54);
    placeChoice (noiseShape, 70);
    placeChoice (ditherBits, 58);
    place (dither.button, row2.removeFromRight (44), comboHeight);
}
