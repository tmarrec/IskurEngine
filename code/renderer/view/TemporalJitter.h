// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

namespace DLSS
{
enum class Mode : u8;
}

namespace TemporalJitter
{
struct Sample
{
    f32 jitterNormX = 0.0f;
    f32 jitterNormY = 0.0f;
};

u32 GetDLSSJitterPhaseCount(DLSS::Mode mode);
Sample ComputeHaltonJitter(u32 frameIndex, u32 renderWidth, u32 renderHeight, u32 phaseCount = 8);
} // namespace TemporalJitter
