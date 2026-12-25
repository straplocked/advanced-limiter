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
#include <functional>
#include <vector>

// Undo history that only contains user edits.
//
// The APVTS is created without an UndoManager, because APVTS records every
// value change into it, including host automation playback and MIDI CC.
// Instead, one undo step is recorded per edit gesture (begin/end, which only
// the plugin's own controls send) and per preset load, as before/after
// snapshots of the affected parameters. Undo and redo set the parameters
// inside a gesture so hosts can record them as automation.
class ParameterUndo : private juce::AudioProcessorListener
{
public:
    ParameterUndo (juce::AudioProcessor& p, juce::UndoManager& um)
        : processor (p), undoManager (um)
    {
        const int n = processor.getParameters().size();
        gestureStart.assign ((size_t) n, 0.0f);
        inGesture.assign ((size_t) n, false);
        processor.addListener (this);
    }

    ~ParameterUndo() override { processor.removeListener (this); }

    // Runs `change` (e.g. a preset load) and records every parameter it
    // moved as a single undo step.
    void performAsOneStep (const std::function<void()>& change)
    {
        const auto before = snapshot();
        {
            const juce::ScopedValueSetter<bool> svs (suppress, true);
            change();
        }
        const auto after = snapshot();

        std::vector<int> idx;
        std::vector<float> b, a;
        for (size_t i = 0; i < before.size(); ++i)
            if (before[i] != after[i])
            {
                idx.push_back ((int) i);
                b.push_back (before[i]);
                a.push_back (after[i]);
            }
        record (std::move (idx), std::move (b), std::move (a));
    }

private:
    struct SetParameters : juce::UndoableAction
    {
        SetParameters (ParameterUndo& o, std::vector<int> i, std::vector<float> b, std::vector<float> a)
            : owner (o), indices (std::move (i)), before (std::move (b)), after (std::move (a)) {}

        bool perform() override { owner.apply (indices, after); return true; }
        bool undo() override    { owner.apply (indices, before); return true; }
        int getSizeInUnits() override { return (int) indices.size(); }

        ParameterUndo& owner;
        std::vector<int> indices;
        std::vector<float> before, after;
    };

    std::vector<float> snapshot() const
    {
        std::vector<float> v;
        for (auto* p : processor.getParameters())
            v.push_back (p->getValue());
        return v;
    }

    void record (std::vector<int> idx, std::vector<float> b, std::vector<float> a)
    {
        if (idx.empty())
            return;
        undoManager.beginNewTransaction();
        // perform() re-applies the "after" values, which are already current: no-op.
        undoManager.perform (new SetParameters (*this, std::move (idx), std::move (b), std::move (a)));
    }

    void apply (const std::vector<int>& indices, const std::vector<float>& values)
    {
        const juce::ScopedValueSetter<bool> svs (suppress, true);
        const auto& params = processor.getParameters();
        for (size_t k = 0; k < indices.size(); ++k)
        {
            auto* p = params[indices[k]];
            if (p == nullptr || p->getValue() == values[k])
                continue;
            p->beginChangeGesture();
            p->setValueNotifyingHost (values[k]);
            p->endChangeGesture();
        }
    }

    static bool onMessageThread() { return juce::MessageManager::existsAndIsCurrentThread(); }

    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}

    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override
    {
        if (suppress || ! onMessageThread() || index < 0 || index >= (int) inGesture.size())
            return;
        gestureStart[(size_t) index] = processor.getParameters()[index]->getValue();
        inGesture[(size_t) index] = true;
    }

    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override
    {
        if (suppress || ! onMessageThread() || index < 0 || index >= (int) inGesture.size()
            || ! inGesture[(size_t) index])
            return;
        inGesture[(size_t) index] = false;
        const float now = processor.getParameters()[index]->getValue();
        if (now != gestureStart[(size_t) index])
            record ({ index }, { gestureStart[(size_t) index] }, { now });
    }

    juce::AudioProcessor& processor;
    juce::UndoManager& undoManager;
    std::vector<float> gestureStart;
    std::vector<bool> inGesture;
    bool suppress = false;
};
