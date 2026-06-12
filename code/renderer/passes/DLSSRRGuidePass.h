// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>

#include "common/Types.h"

#include "renderer/core/Constants.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/view/Camera.h"

class BindlessHeaps;
class RenderDevice;
struct GBuffer;

class DLSSRRGuidePass
{
  public:
    struct PassInput
    {
        const Camera::FrameData& cameraFrameData;
        const DepthTexture& depth;
        const GBuffer& gbuffer;
        XMUINT2 renderSize{};
        u32 frameInFlightIdx = 0;
    };

    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines);
    void InvalidateDescriptorIndices();

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input);

    const Texture& GetDiffuseAlbedoGuide(u32 frameInFlightIdx) const;
    const Texture& GetSpecularAlbedoGuide(u32 frameInFlightIdx) const;

  private:
    SharedPtr<Shader> m_Shader;
    ComPtr<ID3D12RootSignature> m_RootSig;
    ComPtr<ID3D12PipelineState> m_Pso;

    Array<Texture, IE_Constants::frameInFlightCount> m_DiffuseAlbedo;
    Array<Texture, IE_Constants::frameInFlightCount> m_SpecularAlbedo;
};
