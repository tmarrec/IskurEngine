// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "renderer/core/Constants.h"
#include "renderer/core/GpuResource.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Timings.h"
#include "renderer/view/Camera.h"
#include "shaders/CPUGPU.h"

class BindlessHeaps;

class SkyMotionPass
{
  public:
    ~SkyMotionPass();

    void Terminate();
    void CreateResources(const ComPtr<ID3D12Device14>& device);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines);
    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, u32 frameInFlightIndex, const Camera::FrameData& cameraFrameData, D3D12_CPU_DESCRIPTOR_HANDLE motionVectorRtv,
              GpuResource& motionVector, u32 depthSrvIndex, const BindlessHeaps& bindlessHeaps);

  private:
    void ReleaseResources();

    ComPtr<ID3D12RootSignature> m_RootSignature;
    ComPtr<ID3D12PipelineState> m_PipelineState;
    SharedPtr<Shader> m_Shader;
    Array<ComPtr<ID3D12Resource>, IE_Constants::frameInFlightCount> m_ConstantBuffers;
    Array<u8*, IE_Constants::frameInFlightCount> m_MappedConstants = {};
};
