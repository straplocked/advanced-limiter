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

#include <pfs_core/pfs_core.h>
#include "../../presets/PresetManager.h"
#include "../../presets/PresetMetadata.h"
#include "../LookAndFeel/ColourPalette.h"

namespace detail
{
    /** Constructed before the shared panel, which keeps a reference to it. */
    struct PresetBrowserStore
    {
        PresetMetadataStore ownedMetadataStore;
    };
}

/** Preset browser: the shared pfs::PresetBrowserPanel with this plugin's colours. */
class PresetBrowserPanel : private detail::PresetBrowserStore,
                           public pfs::PresetBrowserPanel<PresetManager>
{
public:
    explicit PresetBrowserPanel (PresetManager& pm)
        : pfs::PresetBrowserPanel<PresetManager> (pm, ownedMetadataStore, makeStyle())
    {
    }

private:
    static Style makeStyle()
    {
        Style s;
        s.background   = ColourPalette::background();
        s.bevelLight   = ColourPalette::bevelLight();
        s.textBright   = ColourPalette::textBright();
        s.textDim      = ColourPalette::textDim();
        s.selection    = ColourPalette::gainReduction();
        s.favouriteOn  = ColourPalette::gainReduction();
        s.favouriteOff = ColourPalette::textDim().withAlpha (0.3f);
        s.outlinedHeart = false;
        return s;
    }
};
