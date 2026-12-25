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

#include "../dsp/ChannelConfig.h"

#include "LoudnessRangeMeter.h"
#include <algorithm>
#include <array>
#include <cmath>

/**
 * EBU R128 / ITU-R BS.1770-4 loudness meter: Momentary (400 ms), Short-term
 * (3 s), Integrated (gated) and Loudness Range.
 *
 * - K-weighting designed for the actual sample rate from the BS.1770 analog
 *   prototype (same formulation as libebur128), double precision.
 * - Energy is accumulated in exact 100 ms sub-blocks; M/S are sums of the last
 *   4 / 30 sub-blocks, gating blocks are 400 ms with 75 % overlap (100 ms hop),
 *   independent of the host block size.
 * - Integrated gating uses a 0.01 LU histogram (constant memory, no allocation
 *   on the audio thread, constant CPU however long the programme is).
 *
 * Channels are summed with BS.1770-4 weights (setChannelWeights): stereo 1/1,
 * surround channels +1.5 dB, LFE excluded. Mono input is measured as dual mono
 * (weight 2), matching how a mono source is heard on a stereo system.
 */
class LoudnessMeter
{
public:
    LoudnessMeter() = default;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        computeKWeightCoefficients();
        hopSamples = std::max (1, (int) std::lround (0.1 * sr));
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < ChannelConfig::kMaxChannels; ++ch)
            shelfState[ch] = hpState[ch] = {};
        hopEnergy.fill (0.0);
        hopIndex = 0;
        hopsDone = 0;
        currentEnergy = 0.0;
        currentCount = 0;
        histCount.fill (0);
        histPower.fill (0.0);
        gatedTotalPower = 0.0;
        gatedTotalCount = 0;
        lraMeter.reset();
        momentaryLUFS = shortTermLUFS = integratedLUFS = -100.0;
        maxMomentaryLUFS = maxShortTermLUFS = -100.0;
    }

    void pushBlock (const float* const* channelData, int numChannels, int numSamples)
    {
        const int ch = std::min (numChannels, ChannelConfig::kMaxChannels);
        if (ch <= 0)
            return;

        for (int i = 0; i < numSamples; ++i)
        {
            double e = 0.0;
            for (int c = 0; c < ch; ++c)
            {
                const double y = applyKWeighting ((double) channelData[c][i], c);
                e += weights[(size_t) c] * y * y;
            }

            currentEnergy += e;
            if (++currentCount >= hopSamples)
                finishHop();
        }
    }

    /** BS.1770 channel weights (see ChannelConfig::loudnessWeights). */
    void setChannelWeights (const ChannelConfig::Weights& w)
    {
        for (size_t c = 0; c < weights.size(); ++c)
            weights[c] = (double) w[c];
    }

    double getMomentaryLUFS() const { return momentaryLUFS; }
    double getShortTermLUFS() const { return shortTermLUFS; }
    double getIntegratedLUFS() const { return integratedLUFS; }
    double getMaxMomentaryLUFS() const { return maxMomentaryLUFS; }
    double getMaxShortTermLUFS() const { return maxShortTermLUFS; }
    float getLRA() const { return lraMeter.getLRA(); }

private:
    struct BiquadState { double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0; };
    struct BiquadCoeffs { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };

    static constexpr int kHopsShortTerm = 30;   // 3 s
    static constexpr int kHopsMomentary = 4;    // 400 ms
    static constexpr double kHistMin = -70.0;
    static constexpr double kHistBin = 0.01;
    static constexpr int kHistBins = 8000;      // -70 .. +10 LUFS

    static double toLufs (double power) { return power > 1e-20 ? -0.691 + 10.0 * std::log10 (power) : -100.0; }

    static double processBiquad (double input, BiquadState& s, const BiquadCoeffs& c)
    {
        const double out = c.b0 * input + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
        s.x2 = s.x1; s.x1 = input;
        s.y2 = s.y1; s.y1 = out;
        return out;
    }

    double applyKWeighting (double x, int ch)
    {
        return processBiquad (processBiquad (x, shelfState[ch], shelfCoeffs), hpState[ch], hpCoeffs);
    }

    void computeKWeightCoefficients()
    {
        constexpr double pi = 3.14159265358979323846;

        // Stage 1: high shelf (+4 dB), BS.1770-4 analog prototype
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (pi * f0 / sr);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelfCoeffs.b0 = (Vh + Vb * K / Q + K * K) / a0;
            shelfCoeffs.b1 = 2.0 * (K * K - Vh) / a0;
            shelfCoeffs.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelfCoeffs.a1 = 2.0 * (K * K - 1.0) / a0;
            shelfCoeffs.a2 = (1.0 - K / Q + K * K) / a0;
        }

        // Stage 2: RLB high-pass (~38 Hz). Numerator is (1, -2, 1) per the standard.
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (pi * f0 / sr);
            const double a0 = 1.0 + K / Q + K * K;
            hpCoeffs.b0 = 1.0;
            hpCoeffs.b1 = -2.0;
            hpCoeffs.b2 = 1.0;
            hpCoeffs.a1 = 2.0 * (K * K - 1.0) / a0;
            hpCoeffs.a2 = (1.0 - K / Q + K * K) / a0;
        }
    }

    void finishHop()
    {
        hopEnergy[(size_t) hopIndex] = currentEnergy;
        hopIndex = (hopIndex + 1) % kHopsShortTerm;
        ++hopsDone;
        currentEnergy = 0.0;
        currentCount = 0;

        auto sumLast = [this] (int hops)
        {
            double s = 0.0;
            for (int k = 1; k <= hops; ++k)
                s += hopEnergy[(size_t) ((hopIndex - k + kHopsShortTerm) % kHopsShortTerm)];
            return s / ((double) hops * hopSamples);
        };

        if (hopsDone >= kHopsMomentary)
        {
            const double blockPower = sumLast (kHopsMomentary);
            momentaryLUFS = toLufs (blockPower);
            maxMomentaryLUFS = std::max (maxMomentaryLUFS, momentaryLUFS);

            // Gating block (400 ms, 75 % overlap) for integrated loudness
            if (momentaryLUFS > kHistMin)
            {
                const int bin = std::clamp ((int) std::floor ((momentaryLUFS - kHistMin) / kHistBin), 0, kHistBins - 1);
                histCount[(size_t) bin]++;
                histPower[(size_t) bin] += blockPower;
                gatedTotalPower += blockPower;
                gatedTotalCount++;
                updateIntegrated();
            }
        }

        if (hopsDone >= kHopsShortTerm)
        {
            shortTermLUFS = toLufs (sumLast (kHopsShortTerm));
            maxShortTermLUFS = std::max (maxShortTermLUFS, shortTermLUFS);
            lraMeter.addShortTerm (shortTermLUFS);
        }
    }

    void updateIntegrated()
    {
        const double relGate = toLufs (gatedTotalPower / (double) gatedTotalCount) - 10.0;
        const int firstBin = std::clamp ((int) std::floor ((relGate - kHistMin) / kHistBin) + 1, 0, kHistBins);
        double p = 0.0;
        long long n = 0;
        for (int b = firstBin; b < kHistBins; ++b)
        {
            n += histCount[(size_t) b];
            p += histPower[(size_t) b];
        }
        integratedLUFS = n > 0 ? toLufs (p / (double) n) : -100.0;
    }

    double sr = 48000.0;
    BiquadCoeffs shelfCoeffs, hpCoeffs;
    BiquadState shelfState[ChannelConfig::kMaxChannels], hpState[ChannelConfig::kMaxChannels];
    std::array<double, ChannelConfig::kMaxChannels> weights { 1.0, 1.0 };

    int hopSamples = 4800;
    std::array<double, kHopsShortTerm> hopEnergy {};
    int hopIndex = 0;
    long long hopsDone = 0;
    double currentEnergy = 0.0;
    int currentCount = 0;

    std::array<int, kHistBins> histCount {};
    std::array<double, kHistBins> histPower {};
    double gatedTotalPower = 0.0;
    long long gatedTotalCount = 0;

    LoudnessRangeMeter lraMeter;

    double momentaryLUFS = -100.0;
    double maxMomentaryLUFS = -100.0;
    double maxShortTermLUFS = -100.0;
    double shortTermLUFS = -100.0;
    double integratedLUFS = -100.0;
};
