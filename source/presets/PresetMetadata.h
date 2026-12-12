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

using PresetMetadataEntry = pfs::PresetMetadataEntry;

/** Preset favourites for this plugin (shared pfs::PresetMetadataStore, this plugin's file). */
class PresetMetadataStore : public pfs::PresetMetadataStore
{
public:
    PresetMetadataStore() : pfs::PresetMetadataStore (defaultFile ("AdvancedLimiter")) {}
};
