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
#include "PluginProcessor.h"
#include "parameters/ParameterIDs.h"
#include "dsp/ChannelConfig.h"
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

namespace TestHelpers
{
    constexpr double kPi = 3.14159265358979323846;

    inline double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    /** Independent reference true-peak measurement: 8x band-limited (Kaiser
        windowed sinc, 2 x 64 taps per phase, double precision) interpolation.
        Much longer and more accurate than the 4x / 48-tap BS.1770 filter. */
    inline double referenceTruePeak (const float* x, int n, int startAt = 0)
    {
        constexpr int os = 8;
        constexpr int half = 64;
        constexpr double beta = 9.0;
        static std::vector<double> table = []
        {
            std::vector<double> t ((size_t) (os * (2 * half + 1)));
            for (int ph = 0; ph < os; ++ph)
                for (int m = -half; m <= half; ++m)
                {
                    double tt = (double) m - (double) ph / os;
                    double s = std::abs (tt) < 1e-12 ? 1.0 : std::sin (kPi * tt) / (kPi * tt);
                    double r = tt / (half + 1);
                    double w = std::abs (r) >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - r * r)) / besselI0 (beta);
                    t[(size_t) (ph * (2 * half + 1) + (m + half))] = s * w;
                }
            return t;
        }();

        double peak = 0.0;
        for (int i = std::max (startAt, half); i < n - half; ++i)
        {
            for (int ph = 0; ph < os; ++ph)
            {
                // value at time i + ph/os
                double acc = 0.0;
                const double* h = &table[(size_t) (ph * (2 * half + 1))];
                for (int m = -half; m <= half; ++m)
                    acc += (double) x[i + m] * h[m + half]; // x[i+m] * sinc(m - ph/os)
                peak = std::max (peak, std::abs (acc));
            }
        }
        return peak;
    }

    inline double toDb (double g) { return 20.0 * std::log10 (std::max (g, 1e-12)); }

    /** Owns an AdvancedLimiterProcessor and drives it offline. */
    struct Harness
    {
        std::unique_ptr<AdvancedLimiterProcessor> proc;
        double sampleRate = 48000.0;
        int blockSize = 512;
        int numChannels = 2;

        explicit Harness (double sr = 48000.0, int block = 512, int channels = 2)
            : proc (std::make_unique<AdvancedLimiterProcessor>()), sampleRate (sr), blockSize (block), numChannels (channels)
        {
            if (channels != 2)
            {
                // 1 = mono, 6 = 5.1, 8 = 7.1, 10 = 7.1.2 (ChannelConfig::defaultLayout)
                auto layout = proc->getBusesLayout();
                layout.inputBuses.getReference (0) = ChannelConfig::defaultLayout (channels);
                layout.outputBuses.getReference (0) = ChannelConfig::defaultLayout (channels);
                const bool ok = proc->setBusesLayout (layout);
                jassert (ok);
                juce::ignoreUnused (ok);
            }
            proc->setRateAndBufferSizeDetails (sr, block);
        }

        void set (const char* id, float plainValue)
        {
            auto* p = proc->getAPVTS().getParameter (id);
            jassert (p != nullptr);
            p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
        }

        float get (const char* id)
        {
            return proc->getAPVTS().getRawParameterValue (id)->load();
        }

        void prepare()
        {
            proc->setRateAndBufferSizeDetails (sampleRate, blockSize);
            proc->prepareToPlay (sampleRate, blockSize);
        }

        /** Processes `input` (numChannels x N) in blocks; returns output. */
        juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& input, int block = -1)
        {
            if (block <= 0)
                block = blockSize;

            const int total = input.getNumSamples();
            const int busChannels = proc->getTotalNumInputChannels();
            juce::AudioBuffer<float> out (input.getNumChannels(), total);
            juce::AudioBuffer<float> work (std::max (busChannels, input.getNumChannels()), block);
            juce::MidiBuffer midi;

            for (int pos = 0; pos < total; pos += block)
            {
                const int n = std::min (block, total - pos);
                work.setSize (work.getNumChannels(), n, false, false, true);
                work.clear();
                for (int ch = 0; ch < input.getNumChannels(); ++ch)
                    work.copyFrom (ch, 0, input, ch, pos, n);
                proc->processBlock (work, midi);
                for (int ch = 0; ch < input.getNumChannels(); ++ch)
                    out.copyFrom (ch, pos, work, ch, 0, n);
            }
            return out;
        }
    };

    inline juce::AudioBuffer<float> makeSine (double sr, double freq, double amp, int n, int channels = 2, double phase = 0.0)
    {
        juce::AudioBuffer<float> b (channels, n);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < n; ++i)
                b.setSample (ch, i, (float) (amp * std::sin (2.0 * kPi * freq * i / sr + phase)));
        return b;
    }
}
