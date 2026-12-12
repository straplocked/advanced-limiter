/*
 * Advanced Limiter - Open-source brickwall limiter plugin
 * Copyright (C) 2024-2026 Advanced Limiter contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <atomic>

class MIDILearnManager : private juce::AsyncUpdater
{
public:
    MIDILearnManager (juce::AudioProcessorValueTreeState& state)
        : apvts (state)
    {
    }

    ~MIDILearnManager() override { cancelPendingUpdate(); }

    bool isLearning() const { return learning.load(); }

    void startLearning (const juce::String& parameterID)
    {
        juce::ScopedLock sl (mappingLock);
        learningParamID = parameterID;
        learning.store (true);
    }

    void stopLearning()
    {
        juce::ScopedLock sl (mappingLock);
        learning.store (false);
        learningParamID.clear();
    }

    juce::String getLearningParamID() const
    {
        juce::ScopedLock sl (mappingLock);
        return learningParamID;
    }

    void assignCC (int ccNumber, const juce::String& parameterID)
    {
        juce::ScopedLock sl (mappingLock);
        ccToParam[ccNumber] = parameterID;
    }

    void removeCC (int ccNumber)
    {
        juce::ScopedLock sl (mappingLock);
        ccToParam.erase (ccNumber);
    }

    void clearAll()
    {
        juce::ScopedLock sl (mappingLock);
        ccToParam.clear();
    }

    juce::String getParamForCC (int ccNumber) const
    {
        juce::ScopedLock sl (mappingLock);
        auto it = ccToParam.find (ccNumber);
        if (it != ccToParam.end())
            return it->second;
        return {};
    }

    std::map<int, juce::String> getAllMappings() const
    {
        juce::ScopedLock sl (mappingLock);
        return ccToParam;
    }

    /** Audio thread. Never blocks or allocates: the CC -> parameter map is only
        read under a try-lock (a CC arriving while the UI edits the map is
        skipped), and a learned CC is handed to the message thread. */
    void processMidi (juce::MidiBuffer& midiMessages)
    {
        for (const auto metadata : midiMessages)
        {
            auto msg = metadata.getMessage();

            if (! msg.isController())
                continue;

            const int cc = msg.getControllerNumber();
            const int value = msg.getControllerValue();

            if (learning.load())
            {
                pendingLearnCC.store (cc);
                triggerAsyncUpdate();
                continue;
            }

            juce::RangedAudioParameter* param = nullptr;
            {
                const juce::ScopedTryLock sl (mappingLock);
                if (! sl.isLocked())
                    continue;
                auto it = ccToParam.find (cc);
                if (it != ccToParam.end())
                    param = apvts.getParameter (it->second);
            }

            if (param != nullptr)
                param->setValueNotifyingHost ((float) value / 127.0f);
        }
    }

    void saveToState (juce::ValueTree& parentState) const
    {
        auto existing = parentState.getChildWithName ("MIDILearnMappings");
        if (existing.isValid())
            parentState.removeChild (existing, nullptr);

        juce::ValueTree mappingTree ("MIDILearnMappings");

        juce::ScopedLock sl (mappingLock);
        for (auto& [cc, paramID] : ccToParam)
        {
            juce::ValueTree entry ("Mapping");
            entry.setProperty ("cc", cc, nullptr);
            entry.setProperty ("param", paramID, nullptr);
            mappingTree.addChild (entry, -1, nullptr);
        }

        parentState.addChild (mappingTree, -1, nullptr);
    }

    void loadFromState (const juce::ValueTree& parentState)
    {
        auto mappingTree = parentState.getChildWithName ("MIDILearnMappings");
        if (!mappingTree.isValid())
            return;

        juce::ScopedLock sl (mappingLock);
        ccToParam.clear();

        for (int i = 0; i < mappingTree.getNumChildren(); ++i)
        {
            auto entry = mappingTree.getChild (i);
            int cc = entry.getProperty ("cc", -1);
            juce::String paramID = entry.getProperty ("param", "").toString();
            if (cc >= 0 && cc <= 127 && paramID.isNotEmpty())
                ccToParam[cc] = paramID;
        }
    }

private:
    void handleAsyncUpdate() override
    {
        const int cc = pendingLearnCC.exchange (-1);
        if (cc < 0)
            return;

        juce::ScopedLock sl (mappingLock);
        if (learning.load() && learningParamID.isNotEmpty())
            ccToParam[cc] = learningParamID;
        learning.store (false);
    }

    std::atomic<int> pendingLearnCC { -1 };

    juce::AudioProcessorValueTreeState& apvts;

    mutable juce::CriticalSection mappingLock;
    std::map<int, juce::String> ccToParam;

    std::atomic<bool> learning { false };
    juce::String learningParamID;
};
