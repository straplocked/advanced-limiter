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

#include <atomic>
#include <pfs_core/pfs_core.h>

/** The presets of this plugin. Everything about files and lists is in pfs::PresetLibrary. */
class PresetManager : public pfs::PresetLibrary
{
public:
    explicit PresetManager (juce::AudioProcessorValueTreeState&);

    // Locked: loading a preset leaves Input Gain and Output Level as they are
    void setOutputLocked (bool locked) { outputLocked = locked; }
    bool isOutputLocked() const        { return outputLocked; }

protected:
    bool isGlobal (const juce::String& id) const override;
    bool isMonitoring (const juce::String& id) const override;

private:
    std::atomic<bool> outputLocked { false };
};
