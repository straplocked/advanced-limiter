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

#include "PluginProcessor.h"
#include "ui/components/CompactMeters.h"
#include "ui/components/LimiterDisplay.h"
#include "ui/components/LevelMeterComponent.h"
#include "ui/components/LoudnessPanel.h"
#include "ui/components/InputGainStrip.h"
#include "ui/components/BottomControlStrip.h"
#include "ui/components/HeaderToolbar.h"
#include "ui/components/PresetBrowserPanel.h"
#include "ui/help/HelpOverlay.h"
#include "ui/LookAndFeel/AdvancedLimiterLookAndFeel.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>

class AdvancedLimiterEditor : public pfs::ScaledEditor,
                              public pfs::PresetDropTarget,
                              public juce::Timer
{
public:
    explicit AdvancedLimiterEditor (AdvancedLimiterProcessor&);
    ~AdvancedLimiterEditor() override;

    void timerCallback() override;
    bool keyPressed (const juce::KeyPress& key) override;

    // Mini view: the controls and two wide meters
    void setCompact (bool shouldBeCompact);
    bool isCompact() const { return compact; }

    LevelMeterComponent& getLevelMeter() { return levelMeter; }
    BottomControlStrip& getControlStrip() { return controlStrip; }

private:
    void paintContent (juce::Graphics&) override;
    void layoutContent() override;
    void showViewMenu (juce::Component& button);
    void sizePicked (int width, int height) override;
    void updateSizeLimits();
    float read (const char* parameterID) const;
    void toggleParameter (const char* parameterID);

    AdvancedLimiterProcessor& processorRef;
    AdvancedLimiterLookAndFeel lookAndFeel;

    HeaderToolbar headerToolbar;
    LimiterDisplay limiterDisplay;
    LevelMeterComponent levelMeter;
    CompactMeters compactMeters;
    LoudnessPanel loudnessPanel;
    InputGainStrip inputGainStrip;
    BottomControlStrip controlStrip;
    PresetBrowserPanel presetBrowser;
    HelpOverlay helpOverlay;

    bool compact = false;
    int fullHeight = 0;             // to go back to from the mini view
    juce::ParameterAttachment compactAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdvancedLimiterEditor)
};
