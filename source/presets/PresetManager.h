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
#include "PresetData.h"
#include <atomic>
#include <functional>
#include <vector>

class PresetManager
{
public:
    explicit PresetManager (juce::AudioProcessorValueTreeState& apvts);

    const std::vector<Preset>& getAllPresets() const { return allPresets; }
    std::vector<juce::String> getCategories() const;
    std::vector<const Preset*> getPresetsInCategory (const juce::String& category) const;

    void applyPreset (int presetIndex);
    void nextPreset();
    void previousPreset();

    int getCurrentPresetIndex() const { return currentIndex; }
    juce::String getCurrentPresetName() const;

    bool saveCurrentAsPreset (const juce::String& name);
    bool deleteUserPreset (int presetIndex);
    void rescanUserPresets();
    juce::File getUserPresetsDirectory() const;

    // Settings on the clipboard, to carry them to another instance
    void copySettings() const;
    bool pasteSettings();

    // The settings a new instance starts with
    bool saveUserDefault() const;
    void clearUserDefault() const;
    bool hasUserDefault() const;
    void applyUserDefault();

    // Locked: loading a preset leaves Input Gain and Output Level as they are
    void setOutputLocked (bool locked) { outputLocked = locked; }
    bool isOutputLocked() const        { return outputLocked; }

    // Runs preset loads, so that the owner can make each one undo step
    using UndoableChangeHandler = std::function<void (const std::function<void()>&)>;
    void setUndoableChangeHandler (UndoableChangeHandler handler) { undoableChange = std::move (handler); }

    // Enhanced browser features
    void toggleFavorite (int presetIndex);
    bool isFavorite (int presetIndex) const;
    std::vector<int> searchPresets (const juce::String& query) const;
    std::vector<int> getFavoriteIndices() const;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void presetChanged() = 0;
    };

    void addListener (Listener* l)    { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

private:
    juce::AudioProcessorValueTreeState& apvts;
    std::vector<Preset> allPresets;
    int currentIndex = -1;
    std::atomic<bool> outputLocked { false };
    UndoableChangeHandler undoableChange;

    juce::ListenerList<Listener> listeners;

    void rebuildPresetList();
    std::vector<Preset> loadUserPresetsFromDisk() const;
    bool isGlobal (const juce::String& parameterID) const;
    static bool isMonitoring (const juce::String& parameterID);
    static void setParameter (juce::RangedAudioParameter& parameter, float normalised);
    bool applySettingsXml (const juce::XmlElement& xml, bool withGlobals);
    void asOneStep (const std::function<void()>& change);
    juce::File getUserDefaultFile() const;
    void resetToDefaults();
    void applyPresetData (const LimiterPresetData& data);
    void applyUserPresetFromFile (const juce::File& file);
    void notifyListeners();

    juce::File getFavoritesFile() const;
    void loadFavorites();
    void saveFavorites() const;
    std::vector<juce::String> favoriteNames;
};
