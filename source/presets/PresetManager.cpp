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
#include <juce_gui_basics/juce_gui_basics.h>

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& vts)
    : apvts (vts)
{
    loadFavorites();
    rebuildPresetList();
}

void PresetManager::rebuildPresetList()
{
    allPresets = FactoryPresets::getAll();
    auto userPresets = loadUserPresetsFromDisk();
    allPresets.insert (allPresets.end(), userPresets.begin(), userPresets.end());

    // Mark favorites
    for (auto& preset : allPresets)
    {
        preset.isFavorite = std::find (favoriteNames.begin(), favoriteNames.end(),
                                        preset.name) != favoriteNames.end();
    }
}

std::vector<Preset> PresetManager::loadUserPresetsFromDisk() const
{
    std::vector<Preset> userPresets;
    auto dir = getUserPresetsDirectory();
    if (! dir.isDirectory()) return userPresets;

    for (auto& file : dir.findChildFiles (juce::File::findFiles, false, "*.xml"))
    {
        Preset p;
        p.name = file.getFileNameWithoutExtension();
        p.category = "User";
        p.isFactory = false;
        p.sourceFile = file;
        userPresets.push_back (std::move (p));
    }

    std::sort (userPresets.begin(), userPresets.end(),
        [] (const Preset& a, const Preset& b) { return a.name.compareIgnoreCase (b.name) < 0; });

    return userPresets;
}

juce::File PresetManager::getUserPresetsDirectory() const
{
    auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    auto dir = appData.getChildFile ("Application Support").getChildFile ("Advanced Limiter").getChildFile ("User Presets");
#else
    auto dir = appData.getChildFile ("Advanced Limiter").getChildFile ("User Presets");
#endif
    return dir;
}

std::vector<juce::String> PresetManager::getCategories() const
{
    std::vector<juce::String> cats;
    for (auto& p : allPresets)
        if (std::find (cats.begin(), cats.end(), p.category) == cats.end())
            cats.push_back (p.category);
    return cats;
}

std::vector<const Preset*> PresetManager::getPresetsInCategory (const juce::String& category) const
{
    std::vector<const Preset*> result;
    for (auto& p : allPresets)
        if (p.category == category)
            result.push_back (&p);
    return result;
}

void PresetManager::applyPreset (int presetIndex)
{
    if (presetIndex < 0 || presetIndex >= (int) allPresets.size()) return;

    auto& preset = allPresets[(size_t) presetIndex];

    asOneStep ([&]
    {
        if (! preset.isFactory && preset.sourceFile.existsAsFile())
            applyUserPresetFromFile (preset.sourceFile);
        else
        {
            resetToDefaults();
            applyPresetData (preset.data);
        }
    });

    currentIndex = presetIndex;
    notifyListeners();
}

// Settings that belong to the session or the screen, not to a sound. A preset
// leaves them alone.
bool PresetManager::isGlobal (const juce::String& id) const
{
    for (auto* global : { ParamIDs::kBypass, ParamIDs::kDelta, ParamIDs::kAudition, ParamIDs::kUnityGain, ParamIDs::kSCExternal,
                          ParamIDs::kOversample, ParamIDs::kDitherOn, ParamIDs::kDitherBits, ParamIDs::kNoiseShape,
                          ParamIDs::kDisplayMode, ParamIDs::kMeterScale, ParamIDs::kTruePeakMeter, ParamIDs::kLoudnessTarget,
                          ParamIDs::kLoudnessCustom, ParamIDs::kLoudnessTime, ParamIDs::kLoudnessScale,
                          ParamIDs::kLoudnessRelative, ParamIDs::kLoudnessAutoReset, ParamIDs::kCompactMode })
        if (id == global)
            return true;
    return outputLocked && (id == ParamIDs::kInputGain || id == ParamIDs::kOutputLevel);
}

// Settings for listening. Not even the default settings bring them.
bool PresetManager::isMonitoring (const juce::String& id)
{
    return id == ParamIDs::kBypass || id == ParamIDs::kDelta || id == ParamIDs::kAudition || id == ParamIDs::kUnityGain;
}

void PresetManager::setParameter (juce::RangedAudioParameter& p, float normalised)
{
    // Gesture so hosts in automation-write/touch mode record the change
    p.beginChangeGesture();
    p.setValueNotifyingHost (normalised);
    p.endChangeGesture();
}

bool PresetManager::applySettingsXml (const juce::XmlElement& xml, bool withGlobals)
{
    const auto state = juce::ValueTree::fromXml (xml);
    if (! state.hasType (apvts.state.getType()))
        return false;

    resetToDefaults();
    for (const auto& child : state)
    {
        const auto id = child.getProperty ("id").toString();
        auto* p = apvts.getParameter (id);
        if (p != nullptr && ! (withGlobals ? isMonitoring (id) : isGlobal (id)))
            setParameter (*p, p->convertTo0to1 ((float) child.getProperty ("value")));
    }
    return true;
}

void PresetManager::applyUserPresetFromFile (const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse (file))
        applySettingsXml (*xml, false);
}

void PresetManager::copySettings() const
{
    if (auto xml = apvts.copyState().createXml())
        juce::SystemClipboard::copyTextToClipboard (xml->toString());
}

bool PresetManager::pasteSettings()
{
    auto xml = juce::XmlDocument::parse (juce::SystemClipboard::getTextFromClipboard());
    if (xml == nullptr)
        return false;
    bool applied = false;
    asOneStep ([&] { applied = applySettingsXml (*xml, false); });
    return applied;
}

juce::File PresetManager::getUserDefaultFile() const
{
    return getUserPresetsDirectory().getSiblingFile ("Default Settings.xml");
}

bool PresetManager::saveUserDefault() const
{
    const auto file = getUserDefaultFile();
    file.getParentDirectory().createDirectory();
    auto xml = apvts.copyState().createXml();
    return xml != nullptr && xml->writeTo (file);
}

void PresetManager::clearUserDefault() const { getUserDefaultFile().deleteFile(); }
bool PresetManager::hasUserDefault() const   { return getUserDefaultFile().existsAsFile(); }

void PresetManager::applyUserDefault()
{
    if (hasUserDefault())
        if (auto xml = juce::XmlDocument::parse (getUserDefaultFile()))
            applySettingsXml (*xml, true);
}

void PresetManager::asOneStep (const std::function<void()>& change)
{
    if (undoableChange)
        undoableChange (change);
    else
        change();
}

void PresetManager::resetToDefaults()
{
    for (auto* parameter : apvts.processor.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (parameter); p != nullptr && ! isGlobal (p->getParameterID()))
            setParameter (*p, p->getDefaultValue());
}

void PresetManager::applyPresetData (const LimiterPresetData& data)
{
    const std::pair<const char*, float> values[] = {
        { ParamIDs::kInputGain, data.inputGain },         { ParamIDs::kOutputLevel, data.outputLevel },
        { ParamIDs::kLookahead, data.lookaheadMs },       { ParamIDs::kAttack, data.attackMs },
        { ParamIDs::kRelease, data.releaseMs },           { ParamIDs::kTransientLink, data.transientLink },
        { ParamIDs::kReleaseLink, data.releaseLink },     { ParamIDs::kLimiterStyle, (float) data.style },
        { ParamIDs::kTruePeak, data.truePeak ? 1.0f : 0.0f } };
    for (const auto& [id, value] : values)
        if (auto* p = apvts.getParameter (id); p != nullptr && ! isGlobal (id))
            setParameter (*p, p->convertTo0to1 (value));
}

bool PresetManager::saveCurrentAsPreset (const juce::String& name)
{
    if (name.isEmpty()) return false;

    auto dir = getUserPresetsDirectory();
    dir.createDirectory();

    auto safeName = juce::File::createLegalFileName (name);
    auto file = dir.getChildFile (safeName + ".xml");

    auto state = apvts.copyState();
    auto xml = state.createXml();
    if (xml == nullptr) return false;

    if (! xml->writeTo (file)) return false;

    rebuildPresetList();

    for (int i = 0; i < (int) allPresets.size(); ++i)
    {
        if (! allPresets[(size_t) i].isFactory && allPresets[(size_t) i].name == safeName)
        {
            currentIndex = i;
            break;
        }
    }

    notifyListeners();
    return true;
}

bool PresetManager::deleteUserPreset (int presetIndex)
{
    if (presetIndex < 0 || presetIndex >= (int) allPresets.size()) return false;
    auto& preset = allPresets[(size_t) presetIndex];
    if (preset.isFactory) return false;
    if (! preset.sourceFile.deleteFile()) return false;

    if (currentIndex == presetIndex) currentIndex = -1;
    else if (currentIndex > presetIndex) --currentIndex;

    rebuildPresetList();
    notifyListeners();
    return true;
}

void PresetManager::rescanUserPresets()
{
    auto currentName = getCurrentPresetName();
    rebuildPresetList();
    currentIndex = -1;
    for (int i = 0; i < (int) allPresets.size(); ++i)
    {
        if (allPresets[(size_t) i].name == currentName)
        {
            currentIndex = i;
            break;
        }
    }
    notifyListeners();
}

void PresetManager::nextPreset()
{
    if (allPresets.empty()) return;
    int next = currentIndex + 1;
    if (next >= (int) allPresets.size()) next = 0;
    applyPreset (next);
}

void PresetManager::previousPreset()
{
    if (allPresets.empty()) return;
    int prev = currentIndex - 1;
    if (prev < 0) prev = (int) allPresets.size() - 1;
    applyPreset (prev);
}

juce::String PresetManager::getCurrentPresetName() const
{
    if (currentIndex >= 0 && currentIndex < (int) allPresets.size())
        return allPresets[(size_t) currentIndex].name;
    return "Init";
}

void PresetManager::notifyListeners()
{
    listeners.call ([] (Listener& l) { l.presetChanged(); });
}

// --- Enhanced browser features ---

void PresetManager::toggleFavorite (int presetIndex)
{
    if (presetIndex < 0 || presetIndex >= (int) allPresets.size()) return;

    auto& preset = allPresets[(size_t) presetIndex];
    preset.isFavorite = ! preset.isFavorite;

    if (preset.isFavorite)
        favoriteNames.push_back (preset.name);
    else
        favoriteNames.erase (std::remove (favoriteNames.begin(), favoriteNames.end(), preset.name),
                              favoriteNames.end());

    saveFavorites();
}

bool PresetManager::isFavorite (int presetIndex) const
{
    if (presetIndex < 0 || presetIndex >= (int) allPresets.size()) return false;
    return allPresets[(size_t) presetIndex].isFavorite;
}

std::vector<int> PresetManager::searchPresets (const juce::String& query) const
{
    std::vector<int> results;
    auto lowerQuery = query.toLowerCase();

    for (int i = 0; i < (int) allPresets.size(); ++i)
    {
        if (allPresets[(size_t) i].name.toLowerCase().contains (lowerQuery)
            || allPresets[(size_t) i].category.toLowerCase().contains (lowerQuery))
        {
            results.push_back (i);
        }
    }
    return results;
}

std::vector<int> PresetManager::getFavoriteIndices() const
{
    std::vector<int> indices;
    for (int i = 0; i < (int) allPresets.size(); ++i)
        if (allPresets[(size_t) i].isFavorite)
            indices.push_back (i);
    return indices;
}

juce::File PresetManager::getFavoritesFile() const
{
    return getUserPresetsDirectory().getChildFile (".favorites");
}

void PresetManager::loadFavorites()
{
    favoriteNames.clear();
    auto file = getFavoritesFile();
    if (! file.existsAsFile()) return;

    auto lines = file.loadFileAsString();
    juce::StringArray names;
    names.addTokens (lines, "\n", "");
    for (auto& n : names)
    {
        auto trimmed = n.trim();
        if (trimmed.isNotEmpty())
            favoriteNames.push_back (trimmed);
    }
}

void PresetManager::saveFavorites() const
{
    auto file = getFavoritesFile();
    file.getParentDirectory().createDirectory();

    juce::String content;
    for (auto& name : favoriteNames)
        content += name + "\n";

    file.replaceWithText (content);
}
