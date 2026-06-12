// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/environment/Environments.h"
#include "shaders/CPUGPU.h"

class BindlessHeaps;

class ProceduralSkyPass
{
  public:
    void CreateResources(const ComPtr<ID3D12Device14>& device, BindlessHeaps& bindlessHeaps);
    void CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines);
    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const Environment& environment, const BindlessHeaps& bindlessHeaps);

    void MarkDirty();
    u32 GetSkyCubeSrvIndex() const;

  private:
    static constexpr u32 kSkyCubeSize = 1024;

    void FillConstants(SkyCubeGenConstants& constants, const Environment& environment) const;

    Texture m_SkyCube;
    SharedPtr<Shader> m_Shader;
    ComPtr<ID3D12RootSignature> m_RootSignature;
    ComPtr<ID3D12PipelineState> m_PipelineState;

    bool m_Dirty = true;
    bool m_HasCachedConstants = false;
    SkyCubeGenConstants m_CachedConstants;
};
