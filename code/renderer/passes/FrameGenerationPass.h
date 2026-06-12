// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <d3d12.h>

#include "common/Types.h"
#include "renderer/core/DLSS.h"

struct DepthTexture;
struct GBuffer;
struct RenderTarget;

class FrameGenerationPass
{
  public:
    struct FrameInput
    {
        const DepthTexture& depth;
        const GBuffer& gbuffer;
        const RenderTarget& hudlessColor;
        const RenderTarget& uiColor;
        const RenderTarget& backBuffer;
        XMUINT2 renderSize{};
        XMUINT2 presentSize{};
        u32 streamlineFrameIndex = 0;
        bool enabled = false;
    };

    u32 GetPresentedFrames(bool enabled, u32 streamlineFrameIndex) const;
    void SubmitFrame(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const FrameInput& input) const;

  private:
    static void ValidateRuntimeState(bool enabled, u32 streamlineFrameIndex);
};
