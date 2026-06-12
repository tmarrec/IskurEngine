// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Constants.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Timings.h"
#include "renderer/passes/GBuffer.h"
#include "renderer/scene/Culling.h"

class BindlessHeaps;
class RenderDevice;

class GBufferPass
{
  public:
    void CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines, const SharedPtr<Shader>& amplificationShader);
    void InvalidateDescriptorIndices();

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PrimitiveBuckets& primitiveBuckets, const Vector<Primitive>& primitives,
              DepthTexture& depth, u32 frameInFlightIdx, D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuAddress);

    GBuffer& GetGBuffer(u32 frameInFlightIdx);
    const GBuffer& GetGBuffer(u32 frameInFlightIdx) const;

  private:
    SharedPtr<Shader> m_MeshShader;
    Array<SharedPtr<Shader>, AlphaMode_Count> m_PixelShaders;

    Array<GBuffer, IE_Constants::frameInFlightCount> m_GBuffers = {};
    Array<Array<ComPtr<ID3D12PipelineState>, CullMode_Count>, AlphaMode_Count> m_Psos;
    Array<ComPtr<ID3D12RootSignature>, AlphaMode_Count> m_RootSigs;
};
