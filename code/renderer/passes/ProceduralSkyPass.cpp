// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/ProceduralSkyPass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RuntimeState.h"

#include <cstring>

namespace
{
constexpr u32 kRootConstantsCount = sizeof(SkyCubeGenConstants) / sizeof(u32);
constexpr f32 kSunDiskSoftness = 1.4f;
} // namespace

void ProceduralSkyPass::CreateResources(const ComPtr<ID3D12Device14>& device, BindlessHeaps& bindlessHeaps)
{
    m_SkyCube.Reset();
    m_SkyCube.InvalidateDescriptors();

    D3D12_RESOURCE_DESC resourceDesc = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R16G16B16A16_FLOAT, kSkyCubeSize, kSkyCubeSize, 6, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    CD3DX12_HEAP_PROPERTIES defaultHeap(D3D12_HEAP_TYPE_DEFAULT);
    IE_Check(device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_SkyCube.resource)));
    m_SkyCube.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    m_SkyCube.SetName(L"Procedural Sky Cube");

    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    srv.TextureCube.MostDetailedMip = 0;
    srv.TextureCube.ResourceMinLODClamp = 0.0f;
    srv.TextureCube.MipLevels = 1;
    m_SkyCube.srvIndex = bindlessHeaps.CreateSRV(m_SkyCube.resource, srv);

    D3D12_UNORDERED_ACCESS_VIEW_DESC uav;
    uav.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
    uav.Texture2DArray.FirstArraySlice = 0;
    uav.Texture2DArray.ArraySize = 6;
    uav.Texture2DArray.PlaneSlice = 0;
    uav.Texture2DArray.MipSlice = 0;
    m_SkyCube.uavIndex = bindlessHeaps.CreateUAV(m_SkyCube.resource, uav);

    m_Dirty = true;
    m_HasCachedConstants = false;
}

void ProceduralSkyPass::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines)
{
    Shader::ReloadOrCreate(m_Shader, IE_SHADER_TYPE_COMPUTE, "systems/sky/sky_cube_gen.cs.hlsl", globalDefines);
    PipelineHelpers::CreateComputePipeline(device, m_Shader, m_RootSignature, m_PipelineState);
}

void ProceduralSkyPass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const Environment& environment, const BindlessHeaps& bindlessHeaps)
{
    static_assert(sizeof(SkyCubeGenConstants) == 36 * sizeof(u32));

    SkyCubeGenConstants constants;
    FillConstants(constants, environment);
    if (!m_HasCachedConstants || std::memcmp(&constants, &m_CachedConstants, sizeof(constants)) != 0)
    {
        m_Dirty = true;
    }
    if (!m_Dirty)
    {
        return;
    }

    const Array<ID3D12DescriptorHeap*, 2> descriptorHeaps = bindlessHeaps.GetDescriptorHeaps();
    cmd->SetDescriptorHeaps(descriptorHeaps.size(), descriptorHeaps.data());

    GPU_MARKER_BEGIN(cmd, gpuTimers, "Sky Cube Update");
    {
        m_SkyCube.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(m_RootSignature.Get());
        cmd->SetPipelineState(m_PipelineState.Get());

        cmd->SetComputeRoot32BitConstants(0, kRootConstantsCount, &constants, 0);
        cmd->Dispatch(IE_DivRoundUp(kSkyCubeSize, 8), IE_DivRoundUp(kSkyCubeSize, 8), 6);

        m_SkyCube.UavBarrier(cmd);
        m_SkyCube.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    GPU_MARKER_END(cmd, gpuTimers);

    m_CachedConstants = constants;
    m_HasCachedConstants = true;
    m_Dirty = false;
}

void ProceduralSkyPass::FillConstants(SkyCubeGenConstants& constants, const Environment& environment) const
{
    const Environment::SkySettings& sky = environment.sky;
    const Environment::SkySettings::AtmosphereSettings& atmosphere = sky.atmosphere;

    constants.outUavIndex = m_SkyCube.uavIndex;
    constants.size = kSkyCubeSize;
    constants._pad0 = 0u;
    constants._pad1 = 0u;
    constants.sunDir = environment.sunDir;
    constants.sunIntensity = g_Settings.sunIntensity;
    constants.sunColor = sky.sunColor;
    constants.sunDiskAngleDeg = sky.sunDiskAngleDeg;
    constants.sunDiskSoftness = kSunDiskSoftness;
    constants.sunGlowPower = sky.sunGlowPower;
    constants.sunGlowIntensity = sky.sunGlowIntensity;
    constants.sunDiskIntensityScale = sky.sunDiskIntensityScale;
    constants.atmosphereThicknessKm = atmosphere.atmosphereThicknessKm;
    constants.atmosphereSunIntensityScale = atmosphere.sunIntensityScale;
    constants.mieG = atmosphere.mieG;
    constants._padAfterMieG = 0.0f;
    constants.rayleighScattering = atmosphere.rayleighScattering;
    constants.rayleighScaleHeightKm = atmosphere.rayleighScaleHeightKm;
    constants.mieScattering = atmosphere.mieScattering;
    constants.mieScaleHeightKm = atmosphere.mieScaleHeightKm;
    constants.ozoneAbsorption = atmosphere.ozoneAbsorption;
    constants.ozoneLayerCenterKm = atmosphere.ozoneLayerCenterKm;
    constants.ozoneLayerWidthKm = atmosphere.ozoneLayerWidthKm;
    constants.multiScatteringStrength = atmosphere.multiScatteringStrength;
    constants._pad2 = XMFLOAT2(0.0f, 0.0f);
}

void ProceduralSkyPass::MarkDirty()
{
    m_Dirty = true;
}

u32 ProceduralSkyPass::GetSkyCubeSrvIndex() const
{
    return m_SkyCube.srvIndex;
}
