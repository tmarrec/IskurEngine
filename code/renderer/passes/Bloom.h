// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>

#include "common/Types.h"
#include "renderer/core/Constants.h"
#include "renderer/core/GpuResource.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"

class BindlessHeaps;
class RenderDevice;

class Bloom
{
  public:
    struct PassInput
    {
        GpuResource& source;
        u32 sourceSrvIndex = UINT32_MAX;
        u32 frameInFlightIdx = 0;
        u32 samplerIndex = UINT32_MAX;
    };

    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines);
    void InvalidateDescriptorIndices();

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input);

    const Texture& GetOutputTexture(u32 frameInFlightIdx) const;

  private:
    static constexpr u32 kMaxMipCount = 6;

    u32 m_MipCount = 0;
    Array<XMUINT2, kMaxMipCount> m_MipSizes{};
    Array<Array<Texture, kMaxMipCount>, IE_Constants::frameInFlightCount> m_DownChain{};
    Array<Array<Texture, kMaxMipCount>, IE_Constants::frameInFlightCount> m_UpChain{};

    ComPtr<ID3D12RootSignature> m_DownsampleRootSig;
    ComPtr<ID3D12PipelineState> m_DownsamplePso;
    SharedPtr<Shader> m_DownsampleCs;

    ComPtr<ID3D12RootSignature> m_UpsampleRootSig;
    ComPtr<ID3D12PipelineState> m_UpsamplePso;
    SharedPtr<Shader> m_UpsampleCs;
};
