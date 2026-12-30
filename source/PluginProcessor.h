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
#include <juce_dsp/juce_dsp.h>
#include "dsp/LimiterEngine.h"
#include "parameters/LimiterParameterAttachment.h"
#include "parameters/ParameterUndo.h"
#include "presets/PresetManager.h"
#include "midi/MIDILearnManager.h"
#include "utils/Constants.h"

class AdvancedLimiterProcessor : public juce::AudioProcessor
{
public:
    AdvancedLimiterProcessor();
    ~AdvancedLimiterProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override;

    // Programs are for VST3, which has no MIDI program changes: see pfs::ProgramChange
    int getNumPrograms() override                         { return programs.getNumPrograms (wrapperType); }
    int getCurrentProgram() override                      { return programs.getCurrent(); }
    void setCurrentProgram (int index) override           { programs.receive (index); }
    const juce::String getProgramName (int index) override { return programs.getName (index); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    void updateTrackProperties (const TrackProperties& properties) override { trackLink.setTrackProperties (properties); }

    pfs::TrackLink& getTrackLink() { return trackLink; }
    pfs::SettingsPublisher& getSettingsPublisher() { return *settingsPublisher; }
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &hostTrack; }

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    LimiterEngine& getLimiterEngine() { return limiterEngine; }
    PresetManager& getPresetManager() { return presetManager; }
    LimiterParameterAttachment& getParameterAttachment() { return paramAttachment; }
    juce::UndoManager& getUndoManager() { return undoManager; }
    MIDILearnManager& getMIDILearnManager() { return midiLearnManager; }

    bool isStateA() const { return currentIsA; }
    void toggleAB();
    /** Copies the state you hear to the other slot. */
    void copyToOtherSlot();

    /** Editor size, kept with the session (0 = never set). */
    juce::Point<int> getEditorSize() const { return { editorWidth.load(), editorHeight.load() }; }
    void setEditorSize (int w, int h) { editorWidth = w; editorHeight = h; }

    int getNumMainChannels() const { return getChannelCountOfBus (false, 0); }

private:
    juce::UndoManager undoManager { 30000, 30 };
    juce::AudioProcessorValueTreeState apvts;
    PresetManager presetManager;
    pfs::ProgramChange& programs = presetManager.offerProgramChange();
    LimiterEngine limiterEngine;
    LimiterParameterAttachment paramAttachment;
    MIDILearnManager midiLearnManager;

    bool currentIsA = true;
    juce::ValueTree stateA, stateB;
    juce::CriticalSection abLock;       // hosts may save from another thread
    std::atomic<int> editorWidth { 0 }, editorHeight { 0 };

    // Restarts the loudness measurement when the song starts to play
    void watchTransport (bool autoReset);
    bool wasPlaying = false;

    // Undo history of user edits only (gestures and preset loads), never host
    // automation or MIDI. Created in the constructor body, after the parameters.
    std::unique_ptr<ParameterUndo> parameterUndo;

    // Shares this track's spectrum, so that the EQ and the multiband can show
    // where it clashes with others. Never touches the audio.
    pfs::TrackLink trackLink { pfs::link::PluginKind::limiter };

    // Lets the windows of the other Advanced plugins show and change the settings
    // of this one. Goes first, because it uses everything above.
    pfs::HostTrack hostTrack;
    std::unique_ptr<pfs::SettingsPublisher> settingsPublisher;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdvancedLimiterProcessor)
};
