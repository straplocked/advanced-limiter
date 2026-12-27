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

#include "PresetManager.h"
#include "FactoryPresets.h"
#include "../parameters/ParameterIDs.h"

static pfs::PresetLibrary::Info makeInfo()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    folder = folder.getChildFile ("Application Support");
   #endif
    return { "Advanced Limiter", "AdvancedLimiter", folder.getChildFile ("Advanced Limiter").getChildFile ("User Presets"), {}, 1 };
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state)
    : pfs::PresetLibrary (state, makeInfo(), FactoryPresets::getAll())
{
}

bool PresetManager::isGlobal (const juce::String& id) const
{
    for (const auto* global : { ParamIDs::kBypass, ParamIDs::kDelta, ParamIDs::kAudition, ParamIDs::kUnityGain, ParamIDs::kSCExternal,
                                ParamIDs::kOversample, ParamIDs::kDitherOn, ParamIDs::kDitherBits, ParamIDs::kNoiseShape,
                                ParamIDs::kDisplayMode, ParamIDs::kMeterScale, ParamIDs::kTruePeakMeter, ParamIDs::kLoudnessTarget,
                                ParamIDs::kLoudnessCustom, ParamIDs::kLoudnessTime, ParamIDs::kLoudnessScale,
                                ParamIDs::kLoudnessRelative, ParamIDs::kLoudnessAutoReset, ParamIDs::kCompactMode })
        if (id == global)
            return true;
    return outputLocked && (id == ParamIDs::kInputGain || id == ParamIDs::kOutputLevel);
}

bool PresetManager::isMonitoring (const juce::String& id) const
{
    return id == ParamIDs::kBypass || id == ParamIDs::kDelta || id == ParamIDs::kAudition || id == ParamIDs::kUnityGain;
}
