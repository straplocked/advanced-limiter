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

#include "TruePeakLimiter.h"
#include "TruePeakDetector.h"
#include <algorithm>
#include <cmath>

namespace
{
    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    // Safety margin for the true-peak threshold (residual detector error)
    constexpr float kTruePeakMarginDb = 0.03f;
}

void TruePeakLimiter::prepare (double sampleRate)
{
    sr = sampleRate;

    // ~0.5 ms attack ramp, at least 8 samples
    attack = std::max (8, (int) std::lround (0.0005 * sr));
    hold = attack + kGuard;

    int needed = getLatencySamples() + 2 * kHalfTaps + hold + 4;
    ringSize = 1;
    while (ringSize < needed)
        ringSize <<= 1;
    ringMask = ringSize - 1;

    for (auto& v : input)
        v.assign ((size_t) (2 * ringSize), 0.0f);
    intervalReq.assign ((size_t) ringSize, 1.0f);
    holdVal.assign ((size_t) ringSize, 1.0f);
    holdPos.assign ((size_t) ringSize, 0);
    avgRing.assign ((size_t) ringSize, 1.0f);

    // 8x Kaiser-windowed sinc, cutoff at the base-rate Nyquist frequency
    constexpr double pi = 3.14159265358979323846;
    constexpr double beta = 6.0;
    for (int k = 1; k < kOversample; ++k)
    {
        double sum = 0.0;
        for (int j = 0; j < 2 * kHalfTaps; ++j)
        {
            const int m = j - (kHalfTaps - 1);               // x[r + m]
            const double t = (double) m - (double) k / kOversample;
            const double s = std::sin (pi * t) / (pi * t);
            const double rr = t / (double) kHalfTaps;
            const double w = std::abs (rr) >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - rr * rr)) / besselI0 (beta);
            table[(size_t) k][(size_t) j] = (float) (s * w);
            sum += s * w;
        }
        for (auto& c : table[(size_t) k])
            c = (float) (c / sum);   // unity DC gain per phase
    }

    setReleaseMs (10.0f);
    reset();
}

void TruePeakLimiter::reset()
{
    for (auto& v : input)
        std::fill (v.begin(), v.end(), 0.0f);
    std::fill (intervalReq.begin(), intervalReq.end(), 1.0f);
    std::fill (avgRing.begin(), avgRing.end(), 1.0f);
    prevPhase7.fill (0.0f);
    dqHead = 0;
    dqCount = 0;
    avgSum = (double) attack;
    releasedGain = 1.0f;
    counter = 0;
    lastGrDb = 0.0f;
}

void TruePeakLimiter::setCeiling (float newCeilingDB)
{
    ceilingLin = std::pow (10.0f, newCeilingDB / 20.0f);
    threshold = ceilingLin * std::pow (10.0f, -kTruePeakMarginDb / 20.0f);
}

void TruePeakLimiter::setReleaseMs (float ms)
{
    releaseCoeff = std::exp (-1.0f / (std::max (0.1f, ms) * 0.001f * (float) sr));
}

float TruePeakLimiter::detectPeak (int ch, int64_t r)
{
    // Interpolated values on (r, r+1): phases 1..7, plus the two samples.
    const auto& in = input[(size_t) ch];
    const float x0 = in[(size_t) (r & ringMask)];
    const float x1 = in[(size_t) ((r + 1) & ringMask)];

    float y[kOversample + 1];
    y[0] = x0;
    y[kOversample] = x1;

    // Mirrored ring: the whole window is contiguous (vectorisable inner loop)
    const float* window = in.data() + ((r - (kHalfTaps - 1)) & ringMask);
    for (int k = 1; k < kOversample; ++k)
    {
        const float* h = table[(size_t) k].data();
        float acc = 0.0f;
        for (int j = 0; j < 2 * kHalfTaps; ++j)
            acc += window[j] * h[j];
        y[k] = acc;
    }

    float peak = std::max (std::abs (x0), std::abs (x1));
    for (int k = 0; k < kOversample; ++k)
    {
        const float a = k == 0 ? prevPhase7[(size_t) ch] : y[k - 1];
        const float b = y[k];
        const float c = y[k + 1];
        float p = std::abs (b);
        // Parabolic refinement around a local extremum of the interpolated signal
        if (std::abs (b) >= std::abs (a) && std::abs (b) >= std::abs (c))
        {
            const float denom = a - 2.0f * b + c;
            if (std::abs (denom) > 1e-12f)
            {
                const float d = 0.5f * (a - c) / denom;
                if (std::abs (d) <= 1.0f)
                    p = std::abs (b - 0.25f * (a - c) * d);
            }
        }
        peak = std::max (peak, p);
    }
    prevPhase7[(size_t) ch] = y[kOversample - 1];

    // Also never exceed what a standard ITU-R BS.1770-4 meter reads: its short
    // 48-tap filter can read slightly *higher* than the true waveform for
    // content close to Nyquist, and delivery specs are checked with it.
    const float* w12 = in.data() + ((r - 5) & ringMask);   // x[r-5] .. x[r+6]
    for (int k = 0; k < 4; ++k)
    {
        float acc = 0.0f;
        for (int tap = 0; tap < 12; ++tap)
            acc += w12[11 - tap] * TruePeakDetector::kCoeffs[k][tap];
        peak = std::max (peak, std::abs (acc));
    }
    return peak;
}

void TruePeakLimiter::process (float* const* channels, int numChannels, int numSamples)
{
    const int chCount = std::min (numChannels, ChannelConfig::kMaxChannels);
    const int latency = getLatencySamples();
    const float invAttack = 1.0f / (float) attack;
    float minGain = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const int64_t t = counter;
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float v = channels[ch][i];
            input[(size_t) ch][(size_t) (t & ringMask)] = v;
            input[(size_t) ch][(size_t) ((t & ringMask) + ringSize)] = v;
        }

        // 1. Requirement for sample r = t - kHalfTaps (its full interpolation support is now known)
        const int64_t r = t - kHalfTaps;
        float req = 1.0f;
        if (r >= 0)
        {
            float peakR = 0.0f;
            if (truePeakMode)
            {
                for (int ch = 0; ch < chCount; ++ch)
                    peakR = std::max (peakR, detectPeak (ch, r));       // interval (r, r+1)
                const float reqInterval = peakR > threshold ? threshold / peakR : 1.0f;
                intervalReq[(size_t) (r & ringMask)] = reqInterval;
                req = std::min (reqInterval, intervalReq[(size_t) ((r - 1) & ringMask)]);
            }
            else
            {
                for (int ch = 0; ch < chCount; ++ch)
                    peakR = std::max (peakR, std::abs (input[(size_t) ch][(size_t) (r & ringMask)]));
                req = peakR > ceilingLin ? ceilingLin / peakR : 1.0f;
            }
        }

        // 2. Hold: sliding minimum over `hold` requirements
        while (dqCount > 0 && holdVal[(size_t) ((dqHead + dqCount - 1) & ringMask)] >= req)
            --dqCount;
        holdVal[(size_t) ((dqHead + dqCount) & ringMask)] = req;
        holdPos[(size_t) ((dqHead + dqCount) & ringMask)] = r;
        ++dqCount;
        while (holdPos[(size_t) (dqHead & ringMask)] <= r - hold)
        {
            dqHead = (dqHead + 1) & ringMask;
            --dqCount;
        }
        const float held = holdVal[(size_t) (dqHead & ringMask)];

        // 3. Release: instant attack, one-pole recovery towards the held value
        releasedGain = held < releasedGain ? held : held + (releasedGain - held) * releaseCoeff;

        // 4. Moving average over `attack` samples
        avgSum += (double) releasedGain - (double) avgRing[(size_t) ((t - attack) & ringMask)];
        avgRing[(size_t) (t & ringMask)] = releasedGain;
        const float gain = std::min (1.0f, (float) avgSum * invAttack);
        minGain = std::min (minGain, gain);

        // 5. Apply to the delayed signal
        const int64_t s = t - latency;
        for (int ch = 0; ch < chCount; ++ch)
        {
            float y = s >= 0 ? input[(size_t) ch][(size_t) (s & ringMask)] * gain : 0.0f;
            channels[ch][i] = std::clamp (y, -ceilingLin, ceilingLin);
        }

        ++counter;
    }

    lastGrDb = minGain < 1.0f ? 20.0f * std::log10 (std::max (minGain, 1e-6f)) : 0.0f;
}
