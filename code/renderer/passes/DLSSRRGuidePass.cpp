// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/DLSSRRGuidePass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/passes/GBuffer.h"
#include "shaders/CPUGPU.h"

void DLSSRRGuidePass::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize)
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        ReleaseTextureDescriptors(bindlessHeaps, m_DiffuseAlbedo[i]);
        ReleaseTextureDescriptors(bindlessHeaps, m_SpecularAlbedo[i]);

        RenderDevice::Texture2DCreateDesc desc{};
        desc.size = renderSize;
        desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.createUAV = true;
        desc.SetNamef(L"DLSS RR Diffuse Albedo Guide Frame %u", i);
        renderDevice.CreateTexture2D(bindlessHeaps, m_DiffuseAlbedo[i], desc);

        desc.SetNamef(L"DLSS RR Specular Albedo Guide Frame %u", i);
        renderDevice.CreateTexture2D(bindlessHeaps, m_SpecularAlbedo[i], desc);
    }
}

void DLSSRRGuidePass::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines)
{
    Shader::ReloadOrCreate(m_Shader, IE_SHADER_TYPE_COMPUTE, "systems/dlss/dlss_rr_guides.cs.hlsl", globalDefines);
    PipelineHelpers::CreateComputePipeline(device, m_Shader, m_RootSig, m_Pso);
}

void DLSSRRGuidePass::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        m_DiffuseAlbedo[i].InvalidateDescriptors();
        m_SpecularAlbedo[i].InvalidateDescriptors();
    }
}

void DLSSRRGuidePass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input)
{
    constexpr u32 kGuideDispatchGroupSize = 8u;
    static_assert(sizeof(DLSSRRGuideConstants) == 25u * sizeof(u32));

    const Array<ID3D12DescriptorHeap*, 2> descriptorHeaps = bindlessHeaps.GetDescriptorHeaps();
    cmd->SetDescriptorHeaps(descriptorHeaps.size(), descriptorHeaps.data());

    Texture& diffuseAlbedo = m_DiffuseAlbedo[input.frameInFlightIdx];
    Texture& specularAlbedo = m_SpecularAlbedo[input.frameInFlightIdx];

    GPU_MARKER_BEGIN(cmd, gpuTimers, "DLSS RR Guides");
    {
        diffuseAlbedo.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        specularAlbedo.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        DLSSRRGuideConstants c;
        c.invViewProj = input.cameraFrameData.invViewProj;
        c.cameraPos = input.cameraFrameData.position;
        c.albedoTextureIndex = input.gbuffer.albedo.srvIndex;
        c.normalTextureIndex = input.gbuffer.normal.srvIndex;
        c.materialTextureIndex = input.gbuffer.material.srvIndex;
        c.depthTextureIndex = input.depth.srvIndex;
        c.diffuseAlbedoOutputTextureIndex = diffuseAlbedo.uavIndex;
        c.specularAlbedoOutputTextureIndex = specularAlbedo.uavIndex;

        cmd->SetComputeRootSignature(m_RootSig.Get());
        cmd->SetPipelineState(m_Pso.Get());
        cmd->SetComputeRoot32BitConstants(0, sizeof(c) / sizeof(u32), &c, 0);
        cmd->Dispatch(IE_DivRoundUp(input.renderSize.x, kGuideDispatchGroupSize), IE_DivRoundUp(input.renderSize.y, kGuideDispatchGroupSize), 1);

        diffuseAlbedo.UavBarrier(cmd);
        specularAlbedo.UavBarrier(cmd);

        diffuseAlbedo.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        specularAlbedo.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

const Texture& DLSSRRGuidePass::GetDiffuseAlbedoGuide(const u32 frameInFlightIdx) const
{
    return m_DiffuseAlbedo[frameInFlightIdx];
}

const Texture& DLSSRRGuidePass::GetSpecularAlbedoGuide(const u32 frameInFlightIdx) const
{
    return m_SpecularAlbedo[frameInFlightIdx];
}
