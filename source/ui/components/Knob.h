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

#include <juce_audio_processors/juce_audio_processors.h>
#include <pfs_core/pfs_core.h>
#include "../../midi/MIDILearnManager.h"
#include "../LookAndFeel/ColourPalette.h"
#include <functional>
#include <memory>

// A rotary knob tied to one parameter:
//   drag / wheel          change            Shift-drag    fine
//   double-click          type a value      Cmd/Ctrl-click  back to the default
//   Alt-drag              also moves the linked knob the opposite way
//   right-click           menu, with MIDI learn
class Knob : public juce::Slider
{
public:
    Knob()
    {
        setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    }

    void attach (juce::AudioProcessorValueTreeState& apvts, const char* parameterID, MIDILearnManager& midi)
    {
        parameter = apvts.getParameter (parameterID);
        midiLearn = &midi;
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, parameterID, *this);
        // The attachment turns on double-click and Alt-click to reset
        setDoubleClickReturnValue (false, 0.0);
    }

    // Alt-drag moves `other` by as many dB in the opposite direction
    static void linkInReverse (Knob& a, Knob& b) { a.linked = &b; b.linked = &a; }

    void resetToDefault()
    {
        if (parameter != nullptr)
            setValue (parameter->convertFrom0to1 (parameter->getDefaultValue()), juce::sendNotificationSync);
    }

    void typeValue()
    {
        editor = std::make_unique<juce::TextEditor>();
        editor->setFont (pfs::Fonts::getMono (12.0f));
        editor->setJustification (juce::Justification::centred);
        editor->setColour (juce::TextEditor::backgroundColourId, ColourPalette::background());
        editor->setColour (juce::TextEditor::textColourId, ColourPalette::textBright());
        editor->setColour (juce::TextEditor::outlineColourId, ColourPalette::gainReduction());
        editor->setColour (juce::TextEditor::focusedOutlineColourId, ColourPalette::gainReduction());
        editor->setText (getTextFromValue (getValue()).retainCharacters ("0123456789.-k"), false);
        editor->onReturnKey = [this]
        {
            const auto text = editor->getText().trim();
            if (text.isNotEmpty())
                setValue (getValueFromText (text), juce::sendNotificationSync);
            closeEditor();
        };
        editor->onEscapeKey = [this] { closeEditor(); };
        editor->onFocusLost = [this] { closeEditor(); };
        addAndMakeVisible (*editor);
        editor->setBounds (getLocalBounds().withSizeKeepingCentre (juce::jmin (62, getWidth()), 20));
        editor->selectAll();
        editor->grabKeyboardFocus();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = false;
        if (e.mods.isPopupMenu())
        {
            showMenu();
            return;
        }
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            resetToDefault();
            return;
        }
        dragging = true;
        setMouseDragSensitivity (e.mods.isShiftDown() ? 1500 : 250);
        reverse = e.mods.isAltDown() && linked != nullptr;
        if (reverse)
        {
            startValue = getValue();
            linkedStart = linked->getValue();
            linked->parameter->beginChangeGesture();
        }
        juce::Slider::mouseDown (withoutModifiers (e));
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;
        juce::Slider::mouseDrag (withoutModifiers (e));
        if (reverse)
        {
            const auto range = linked->parameter->getNormalisableRange();
            const auto target = juce::jlimit (range.start, range.end, (float) (linkedStart - (getValue() - startValue)));
            linked->parameter->setValueNotifyingHost (linked->parameter->convertTo0to1 (target));
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;
        juce::Slider::mouseUp (withoutModifiers (e));
        if (reverse)
            linked->parameter->endChangeGesture();
        dragging = reverse = false;
    }

    void mouseDoubleClick (const juce::MouseEvent&) override { typeValue(); }

private:
    // Slider has uses of its own for Cmd and Alt while dragging
    static juce::MouseEvent withoutModifiers (const juce::MouseEvent& e)
    {
        return { e.source, e.position, e.mods.withOnlyMouseButtons(), e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY,
                 e.eventComponent, e.originalComponent, e.eventTime, e.mouseDownPosition, e.mouseDownTime,
                 e.getNumberOfClicks(), e.mouseWasDraggedSinceMouseDown() };
    }

    void closeEditor()
    {
        // The editor may be calling us: let it finish first
        if (editor != nullptr)
        {
            editor->onFocusLost = nullptr;
            juce::MessageManager::callAsync ([old = std::shared_ptr<juce::TextEditor> (std::move (editor))]
            {
                if (auto* parent = old->getParentComponent())
                    parent->removeChildComponent (old.get());
            });
        }
    }

    int mappedCC() const
    {
        for (const auto& [cc, id] : midiLearn->getAllMappings())
            if (id == parameter->getParameterID())
                return cc;
        return -1;
    }

    void showMenu()
    {
        if (parameter == nullptr)
            return;
        const int cc = mappedCC();
        const bool learning = midiLearn->getLearningParamID() == parameter->getParameterID();
        juce::PopupMenu menu;
        menu.addSectionHeader (parameter->getName (40));
        menu.addItem (1, "Type a value");
        menu.addItem (2, "Reset to default");
        menu.addSeparator();
        menu.addItem (3, learning ? "Cancel MIDI learn" : "MIDI learn: move a control next");
        if (cc >= 0)
            menu.addItem (4, "Forget MIDI CC " + juce::String (cc));

        juce::Component::SafePointer<Knob> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, learning, cc] (int result)
        {
            if (safe == nullptr)
                return;
            if (result == 1)      safe->typeValue();
            else if (result == 2) safe->resetToDefault();
            else if (result == 3) learning ? safe->midiLearn->stopLearning()
                                           : safe->midiLearn->startLearning (safe->parameter->getParameterID());
            else if (result == 4) safe->midiLearn->removeCC (cc);
        });
    }

    juce::RangedAudioParameter* parameter = nullptr;
    MIDILearnManager* midiLearn = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    std::unique_ptr<juce::TextEditor> editor;
    Knob* linked = nullptr;
    bool dragging = false, reverse = false;
    double startValue = 0.0, linkedStart = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};

// A knob with its name above and its value below.
class LabelledKnob : public juce::Component
{
public:
    using Format = std::function<juce::String (double)>;

    LabelledKnob (const juce::String& name, Format f) : format (std::move (f))
    {
        setInterceptsMouseClicks (false, true);
        title.setText (name, juce::dontSendNotification);
        setup (title, pfs::Fonts::getBody (10.0f), ColourPalette::textDim());
        setup (value, pfs::Fonts::getMono (11.0f), ColourPalette::axisText());
        addAndMakeVisible (knob);
        knob.onValueChange = [this] { updateText(); };
    }

    void attach (juce::AudioProcessorValueTreeState& apvts, const char* parameterID, MIDILearnManager& midi,
                 const juce::String& helpID)
    {
        knob.setComponentID (helpID);
        knob.attach (apvts, parameterID, midi);
        updateText();
    }

    void updateText() { value.setText (format (knob.getValue()), juce::dontSendNotification); }

    void resized() override
    {
        auto area = getLocalBounds();
        title.setBounds (area.removeFromTop (14));
        value.setBounds (area.removeFromBottom (14));
        knob.setBounds (area);
    }

    Knob knob;

private:
    void setup (juce::Label& label, const juce::Font& font, juce::Colour colour)
    {
        label.setJustificationType (juce::Justification::centred);
        label.setFont (font);
        label.setColour (juce::Label::textColourId, colour);
        label.setMinimumHorizontalScale (0.8f);
        label.setBorderSize ({});
        addAndMakeVisible (label);
    }

    juce::Label title, value;
    Format format;
};
