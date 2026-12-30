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

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "parameters/ParameterLayout.h"
#include "parameters/ParameterIDs.h"
#include "dsp/ChannelConfig.h"

AdvancedLimiterProcessor::AdvancedLimiterProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                      .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "AdvancedLimiterState", ParameterLayout::createLayout()),
      presetManager (apvts),
      midiLearnManager (apvts)
{
    trackLink.setChangeHandler ([this] { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); });
    paramAttachment.init (apvts);
    presetManager.applyUserDefault();
    parameterUndo = std::make_unique<ParameterUndo> (*this, undoManager);
    presetManager.setUndoableChangeHandler ([this] (const std::function<void()>& change)
    {
        parameterUndo->performAsOneStep (change);
    });

    // Report a sensible latency before the first prepareToPlay (some hosts and
    // validators query it right after instantiation); refined in prepareToPlay.
    limiterEngine.updateParameters (paramAttachment.getCurrentParameters());
    setLatencySamples (limiterEngine.getLatencySamples());

    pfs::SettingsPublisher::Plugin plugin;
    plugin.controls = { ParamIDs::kInputGain, ParamIDs::kOutputLevel, ParamIDs::kRelease, ParamIDs::kLimiterStyle,
                        ParamIDs::kAttack, ParamIDs::kLookahead, ParamIDs::kTruePeak, ParamIDs::kUnityGain,
                        ParamIDs::kTransientLink, ParamIDs::kReleaseLink, ParamIDs::kOversample, ParamIDs::kDitherOn };
    plugin.shortNames = { "Gain", "Output", "", "Style", "", "", "", "", "Trans. Link", "", "", "" };
    plugin.units = { " dB", " dB", " ms", "", " ms", " ms", "", "", " %", " %" };
    plugin.bypass = ParamIDs::kBypass;
    plugin.hostTrack = &hostTrack;
    plugin.describe = [this] (pfs::link::InstanceState& state)
    {
        state.hasReduction = 1;
        state.reductionDb = limiterEngine.getMeterData().getReduction();
    };
    settingsPublisher = std::make_unique<pfs::SettingsPublisher> (trackLink, apvts, undoManager, presetManager, plugin);
}

AdvancedLimiterProcessor::~AdvancedLimiterProcessor() = default;

const juce::String AdvancedLimiterProcessor::getName() const
{
    return JucePlugin_Name;
}

void AdvancedLimiterProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    limiterEngine.updateParameters (paramAttachment.getCurrentParameters());
    limiterEngine.prepare (sampleRate, samplesPerBlock, getChannelLayoutOfBus (false, 0));
    trackLink.prepare (sampleRate);
    setLatencySamples (limiterEngine.getLatencySamples());
}

void AdvancedLimiterProcessor::releaseResources()
{
    limiterEngine.reset();
}

bool AdvancedLimiterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto mainOutput = layouts.getMainOutputChannelSet();
    auto mainInput = layouts.getMainInputChannelSet();

    // Mono, stereo and surround up to 7.1.2 (ChannelConfig), input == output
    if (! ChannelConfig::isSupported (mainOutput))
        return false;

    if (mainOutput != mainInput)
        return false;

    // Sidechain: disabled, mono, stereo, or the same channels as the track
    if (layouts.inputBuses.size() > 1)
    {
        auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono()
            && sc != juce::AudioChannelSet::stereo() && sc != mainInput)
            return false;
    }

    return true;
}

void AdvancedLimiterProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                              juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // Clear unused output channels
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    // Read parameters
    auto params = paramAttachment.getCurrentParameters();
    limiterEngine.updateParameters (params);
    watchTransport (params.loudnessAutoReset);

    // Process MIDI learn CC mappings
    midiLearnManager.processMidi (midiMessages);
    programs.processMidi (midiMessages);

    // Process limiter on the main bus only. When the host enables the sidechain
    // bus, `buffer` also carries its channels after the main ones, and the
    // engine is prepared for the main channel count only.
    auto mainBuffer = getBusBuffer (buffer, true, 0);

    // External sidechain (detection key) when the host enabled that bus
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled()
        && getBus (true, 1)->getNumberOfChannels() > 0)
    {
        auto scBuffer = getBusBuffer (buffer, true, 1);
        limiterEngine.process (mainBuffer, &scBuffer);
    }
    else
    {
        limiterEngine.process (mainBuffer);
    }

    trackLink.pushOutput (mainBuffer);

    // Report latency changes (lookahead / oversampling). JUCE forwards this to
    // the host asynchronously; the value is also set in prepareToPlay().
    const int latency = limiterEngine.getLatencySamples();
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

void AdvancedLimiterProcessor::watchTransport (bool autoReset)
{
    bool playing = false;
    if (auto* transport = getPlayHead())
        if (const auto position = transport->getPosition())
            playing = position->getIsPlaying();

    if (playing && ! wasPlaying && autoReset)
    {
        limiterEngine.getMeterData().resetLoudness();
        limiterEngine.getMeterData().resetStatistics();
    }
    wasPlaying = playing;
}

juce::AudioProcessorParameter* AdvancedLimiterProcessor::getBypassParameter() const
{
    // Host bypass drives our own latency-compensated, click-free bypass
    return apvts.getParameter (ParamIDs::kBypass);
}

juce::AudioProcessorEditor* AdvancedLimiterProcessor::createEditor()
{
    return new AdvancedLimiterEditor (*this);
}

void AdvancedLimiterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    midiLearnManager.saveToState (state);
    presetManager.writeSelection (state);
    state.appendChild (trackLink.toValueTree(), nullptr);
    state.setProperty ("editorWidth", editorWidth.load(), nullptr);
    state.setProperty ("editorHeight", editorHeight.load(), nullptr);
    state.setProperty ("lockOutput", presetManager.isOutputLocked(), nullptr);

    // Both A/B slots travel with the session
    {
        const juce::ScopedLock sl (abLock);
        juce::ValueTree ab ("ABState");
        ab.setProperty ("current", currentIsA ? "A" : "B", nullptr);
        const auto& other = currentIsA ? stateB : stateA;
        if (other.isValid())
            ab.appendChild (other.createCopy(), nullptr);
        state.appendChild (ab, nullptr);
    }
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void AdvancedLimiterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        midiLearnManager.loadFromState (state);

        // Name and priority on the track link (absent in older sessions)
        auto linkTree = state.getChildWithName (pfs::TrackLink::stateType);
        trackLink.fromValueTree (linkTree);
        if (linkTree.isValid())
            state.removeChild (linkTree, nullptr);

        editorWidth = state.getProperty ("editorWidth", 0);
        editorHeight = state.getProperty ("editorHeight", 0);
        presetManager.setOutputLocked (state.getProperty ("lockOutput", false));

        if (auto ab = state.getChildWithName ("ABState"); ab.isValid())
        {
            const juce::ScopedLock sl (abLock);
            currentIsA = ab.getProperty ("current", "A").toString() != "B";
            stateA = stateB = {};
            (currentIsA ? stateB : stateA) = ab.getChild (0).createCopy();
            state.removeChild (ab, nullptr);
        }

        apvts.replaceState (state);
        presetManager.readSelection (state);
    }
}

void AdvancedLimiterProcessor::toggleAB()
{
    const juce::ScopedLock sl (abLock);
    (currentIsA ? stateA : stateB) = apvts.copyState();
    const auto& next = currentIsA ? stateB : stateA;
    if (next.isValid())
        apvts.replaceState (next.createCopy());
    currentIsA = ! currentIsA;
}

void AdvancedLimiterProcessor::copyToOtherSlot()
{
    const juce::ScopedLock sl (abLock);
    (currentIsA ? stateB : stateA) = apvts.copyState();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AdvancedLimiterProcessor();
}
