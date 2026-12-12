/*
 * Advanced Limiter - Open-source brickwall limiter plugin
 * Copyright (C) 2024-2026 Advanced Limiter contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <pfs_core/pfs_core.h>

// Lock-free MIDI CC learn, shared by the Advanced plugins (pfs-core).
using MIDILearnManager = pfs::MIDILearnManager;
