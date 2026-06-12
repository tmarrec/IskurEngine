// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Constants.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/scene/Culling.h"

class BindlessHeaps;
class RenderDevice;

class DepthPrePass
{
  public:
    void CreateResources(RenderDevice& renderDevice, const XMUINT2& renderSize);
    void CreateDepthSRVs(BindlessHeaps& bindlessHeaps);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines, const SharedPtr<Shader>& amplificationShader);
    void InvalidateDescriptorIndices();

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PrimitiveBuckets& primitiveBuckets, const Vector<Primitive>& primitives, u32 frameInFlightIdx,
              D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuAddress);

    DepthTexture& GetDepthTexture(u32 frameInFlightIdx);
    const DepthTexture& GetDepthTexture(u32 frameInFlightIdx) const;

  private:
    Array<ComPtr<ID3D12PipelineState>, CullMode_Count> m_OpaquePSO;
    ComPtr<ID3D12RootSignature> m_OpaqueRootSig;
    Array<ComPtr<ID3D12PipelineState>, CullMode_Count> m_AlphaTestPSO;
    ComPtr<ID3D12RootSignature> m_AlphaTestRootSig;
    Array<DepthTexture, IE_Constants::frameInFlightCount> m_Dsvs;
    ComPtr<ID3D12DescriptorHeap> m_DsvHeap;
    SharedPtr<Shader> m_OpaqueMeshShader;
    SharedPtr<Shader> m_AlphaTestMeshShader;
    SharedPtr<Shader> m_AlphaTestShader;
};
