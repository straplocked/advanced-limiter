/*
 * Advanced Limiter - Open-source brickwall limiter plugin
 * Copyright (C) 2024-2026 Advanced Limiter contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Runs the shared conformance tests (pfs-core/test) on this plugin.
 */

#define PFS_TEST_IMPLEMENTATION 1
#include <pfs_test/pfs_test.h>
#include <pfs_test/Presets.h>
#include <pfs_test/TrackLink.h>
#include <pfs_test/Window.h>
#include <pfs_test/AllPlugins.h>
#include "PluginProcessor.h"
#include "parameters/ParameterIDs.h"
#include "dsp/ChannelConfig.h"

namespace
{
    using juce::AudioProcessor;
    using pfs::test::setParam;

    pfs::test::Config makeConfig()
    {
        pfs::test::Config c;
        c.category = "AdvancedLimiter";
        c.create = [] { return std::make_unique<AdvancedLimiterProcessor>(); };
        c.layouts = { ChannelConfig::defaultLayout (1), ChannelConfig::defaultLayout (2),
                      ChannelConfig::defaultLayout (6), ChannelConfig::defaultLayout (10),
                      ChannelConfig::defaultLayout (16) };

        // The kit's level is well below the ceiling, so nothing limits.
        auto neutral = [] (float lookaheadMs, int oversampling, bool truePeak)
        {
            return [=] (AudioProcessor& p)
            {
                setParam (p, ParamIDs::kLookahead, lookaheadMs);
                setParam (p, ParamIDs::kOversample, (float) oversampling);
                setParam (p, ParamIDs::kTruePeak, truePeak ? 1.0f : 0.0f);
            };
        };
        c.neutral = { { "true peak", neutral (2.0f, 0, true) },
                      { "sample peak", neutral (0.05f, 0, false) },
                      { "lookahead 5 ms + 4x", neutral (5.0f, 2, true) },
                      { "16x", neutral (1.0f, 4, true) },
                      { "32x", neutral (1.0f, 5, true) } };

        auto working = [] (int style, int oversampling)
        {
            return [=] (AudioProcessor& p)
            {
                setParam (p, ParamIDs::kInputGain, 12.0f);
                setParam (p, ParamIDs::kLimiterStyle, (float) style);
                setParam (p, ParamIDs::kOversample, (float) oversampling);
            };
        };
        c.busy = { { "style 1", working (0, 0) },
                   { "style 5, 4x", working (4, 2) },
                   { "style 8, unity gain + DC filter", [=] (AudioProcessor& p)
                   {
                       working (7, 0) (p);
                       setParam (p, ParamIDs::kUnityGain, 1.0f);
                       setParam (p, ParamIDs::kDCFilter, 1.0f);
                   } } };

        c.sweepBase = working (0, 0);
        pfs::test::addFactoryPresets<AdvancedLimiterProcessor> (c);
        return c;
    }
}

static pfs::test::ConformanceTests conformanceTests (makeConfig());
static pfs::test::TrackLinkTests<AdvancedLimiterProcessor> trackLinkTests ("AdvancedLimiter");
static pfs::test::PresetTests<AdvancedLimiterProcessor> presetTests ("AdvancedLimiter", "release");
static pfs::test::WindowTests<AdvancedLimiterProcessor> windowTests ("AdvancedLimiter");
static pfs::test::AllPluginsTests<AdvancedLimiterProcessor> allPluginsTests ("AdvancedLimiter");
