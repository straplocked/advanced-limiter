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

#include <pfs_test/Presets.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const pfs::test::TemporaryPresetFolder presets;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);

    // Optional argument: only run tests whose name contains this text
    const juce::String filter = argc > 1 ? juce::String (argv[1]) : juce::String();

    juce::Array<juce::UnitTest*> selected;
    // Opt-in categories: "bench" (CPU benchmark), "screenshots" (documentation
    // renders, see Screenshots.cpp; set ADVANCED_LIMITER_SHOT_DIR for the output),
    // "styles" (bass THD of every style, StyleReport.cpp)
    const juce::String category = filter.equalsIgnoreCase ("bench")       ? "Benchmark"
                                : filter.equalsIgnoreCase ("screenshots") ? "Screenshots"
                                : filter.equalsIgnoreCase ("styles")      ? "StyleReport"
                                                                          : "AdvancedLimiter";
    for (auto* t : juce::UnitTest::getTestsInCategory (category))
        if (filter.isEmpty() || category != "AdvancedLimiter" || t->getName().containsIgnoreCase (filter))
            selected.add (t);

    runner.runTests (selected);

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::printf ("\n==== %d test group(s), %d failure(s) ====\n", runner.getNumResults(), failures);
    return failures > 0 ? 1 : 0;
}
