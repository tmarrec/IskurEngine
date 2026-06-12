// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/view/Camera.h"

class BindlessHeaps;
class RenderDevice;
struct DepthTexture;
struct Environment;
struct GBuffer;

class PathTracePass
{
  public:
    struct PassInput
    {
        const Camera::FrameData& cameraFrameData;
        const DepthTexture& depth;
        const GBuffer& gbuffer;
        const Environment& environment;
        XMUINT2 renderSize{};
        u32 frameIndex = 0;
        u32 tlasSrvIndex = UINT_MAX;
        u32 rtPrimInfoBufferIndex = UINT_MAX;
        u32 materialsBufferIndex = 0;
        u32 skyCubeIndex = 0;
        u32 samplerIndex = 0;
    };

    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize);
    void InvalidateDescriptorIndices();
    void CreatePipelines(const ComPtr<ID3D12Device14>& device);
    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input);

    Texture& GetOutputTexture();
    const Texture& GetOutputTexture() const;
    const Texture& GetHitDistanceTexture() const;

  private:
    SharedPtr<Shader> m_Shader;
    ComPtr<ID3D12Resource> m_MissShaderTable;
    ComPtr<ID3D12Resource> m_HitGroupShaderTable;
    ComPtr<ID3D12Resource> m_RayGenShaderTable;
    ComPtr<ID3D12RootSignature> m_RootSig;
    ComPtr<ID3D12StateObject> m_DxrStateObject;
    Texture m_OutputTexture;
    Texture m_HitDistanceTexture;
};
