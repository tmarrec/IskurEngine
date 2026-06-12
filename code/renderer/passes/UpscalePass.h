// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Constants.h"
#include "renderer/core/DLSS.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/passes/GBuffer.h"

class BindlessHeaps;
class RenderDevice;

class UpscalePass
{
  public:
    struct PassInput
    {
        const Texture& colorInput;
        const Texture& specularHitDistance;
        const Texture& diffuseAlbedoGuide;
        const Texture& specularAlbedoGuide;
        const Texture& exposure;
        const DepthTexture& depth;
        const GBuffer& gbuffer;
        XMUINT2 renderSize{};
        XMUINT2 presentSize{};
        XMFLOAT4X4 invView{};
        DLSS::Mode mode = DLSS::Mode::Quality;
        u32 frameInFlightIdx = 0;
        u32 streamlineFrameIndex = 0;
    };

    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize);
    void InvalidateDescriptorIndices();

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PassInput& input);

    Texture& GetOutputTexture(u32 frameInFlightIdx);
    const Texture& GetOutputTexture(u32 frameInFlightIdx) const;

  private:
    Array<Texture, IE_Constants::frameInFlightCount> m_Outputs;
};
