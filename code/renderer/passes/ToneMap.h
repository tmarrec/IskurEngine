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

class BindlessHeaps;
class RenderDevice;

class ToneMap
{
  public:
    struct ToneMappingPassInput
    {
        D3D12_VIEWPORT viewport = {};
        D3D12_RECT rect = {};
        u32 frameInFlightIdx = 0;
        u32 sourceTextureIndex = UINT32_MAX;
        u32 bloomTextureIndex = UINT32_MAX;
        u32 exposureTextureIndex = UINT32_MAX;
        u32 samplerIndex = UINT32_MAX;
    };

    struct PresentCompositePassInput
    {
        D3D12_VIEWPORT viewport = {};
        D3D12_RECT rect = {};
        u32 frameInFlightIdx = 0;
        u32 samplerIndex = UINT32_MAX;
    };

    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines);
    void InvalidateDescriptorIndices();

    void PassToneMapping(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const ToneMappingPassInput& input);
    void PassPresentComposite(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PresentCompositePassInput& input);

    RenderTarget& GetHudlessRenderTarget(u32 frameInFlightIdx);
    RenderTarget& GetUiRenderTarget(u32 frameInFlightIdx);
    RenderTarget& GetBackBufferRenderTarget(u32 frameInFlightIdx);
    const RenderTarget& GetHudlessRenderTarget(u32 frameInFlightIdx) const;
    const RenderTarget& GetUiRenderTarget(u32 frameInFlightIdx) const;
    const RenderTarget& GetBackBufferRenderTarget(u32 frameInFlightIdx) const;

  private:
    ComPtr<ID3D12RootSignature> m_RootSig;
    ComPtr<ID3D12PipelineState> m_Pso;

    Array<RenderTarget, IE_Constants::frameInFlightCount> m_SdrRt;
    ComPtr<ID3D12DescriptorHeap> m_RtvHeap;
    Array<RenderTarget, IE_Constants::frameInFlightCount> m_UiRt;
    ComPtr<ID3D12DescriptorHeap> m_UiRtvHeap;
    Array<RenderTarget, IE_Constants::frameInFlightCount> m_BackBufferRt;
    ComPtr<ID3D12DescriptorHeap> m_BackBufferRtvHeap;
    SharedPtr<Shader> m_PxShader;
    SharedPtr<Shader> m_ComposePxShader;
    ComPtr<ID3D12RootSignature> m_ComposeRootSig;
    ComPtr<ID3D12PipelineState> m_ComposePso;
};
