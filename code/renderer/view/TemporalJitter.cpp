// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/view/TemporalJitter.h"

#include "renderer/core/DLSS.h"

namespace
{
f32 Halton(u32 index, u32 base)
{
    f32 f = 1.0f;
    f32 r = 0.0f;
    while (index > 0)
    {
        f /= static_cast<f32>(base);
        r += f * static_cast<f32>(index % base);
        index /= base;
    }
    return r;
}
} // namespace

u32 TemporalJitter::GetDLSSJitterPhaseCount(const DLSS::Mode mode)
{
    switch (mode)
    {
    case DLSS::Mode::DLAA:
        return 32;
    case DLSS::Mode::Quality:
        return 48;
    case DLSS::Mode::Balanced:
        return 64;
    case DLSS::Mode::Performance:
        return 96;
    case DLSS::Mode::UltraPerformance:
        return 144;
    }

    IE_Assert(false);
    return 8;
}

TemporalJitter::Sample TemporalJitter::ComputeHaltonJitter(u32 frameIndex, u32 renderWidth, u32 renderHeight, u32 phaseCount)
{
    IE_Assert(renderWidth > 0);
    IE_Assert(renderHeight > 0);
    IE_Assert(phaseCount > 0);

    const u32 jitterIndex = (frameIndex % phaseCount) + 1;
    const f32 jitterPxX = Halton(jitterIndex, 2) - 0.5f;
    const f32 jitterPxY = Halton(jitterIndex, 3) - 0.5f;

    Sample jitter;
    jitter.jitterNormX = jitterPxX * 2.0f / static_cast<f32>(renderWidth);
    jitter.jitterNormY = -jitterPxY * 2.0f / static_cast<f32>(renderHeight);
    return jitter;
}
