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
      apvts (*this, &undoManager, "AdvancedLimiterState", ParameterLayout::createLayout()),
      presetManager (apvts),
      midiLearnManager (apvts)
{
    trackLink.setChangeHandler ([this] { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); });
    paramAttachment.init (apvts);

    // Report a sensible latency before the first prepareToPlay (some hosts and
    // validators query it right after instantiation); refined in prepareToPlay.
    limiterEngine.updateParameters (paramAttachment.getCurrentParameters());
    setLatencySamples (limiterEngine.getLatencySamples());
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

    // Sidechain can be disabled or stereo
    if (layouts.inputBuses.size() > 1)
    {
        auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono()
            && sc != juce::AudioChannelSet::stereo())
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

    // Process MIDI learn CC mappings
    midiLearnManager.processMidi (midiMessages);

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
    state.appendChild (trackLink.toValueTree(), nullptr);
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

        apvts.replaceState (state);
    }
}

void AdvancedLimiterProcessor::toggleAB()
{
    if (currentIsA)
    {
        stateA = apvts.copyState();
        if (stateB.isValid())
            apvts.replaceState (stateB);
    }
    else
    {
        stateB = apvts.copyState();
        if (stateA.isValid())
            apvts.replaceState (stateA);
    }
    currentIsA = ! currentIsA;
}

void AdvancedLimiterProcessor::copyAtoB()
{
    if (currentIsA)
        stateB = apvts.copyState();
    else
    {
        stateB = stateA.createCopy();
        apvts.replaceState (stateB);
    }
}

void AdvancedLimiterProcessor::copyBtoA()
{
    if (! currentIsA)
        stateA = apvts.copyState();
    else
    {
        stateA = stateB.createCopy();
        apvts.replaceState (stateA);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AdvancedLimiterProcessor();
}
