// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/SkyMotionPass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"

SkyMotionPass::~SkyMotionPass()
{
    ReleaseResources();
}

void SkyMotionPass::Terminate()
{
    ReleaseResources();
}

void SkyMotionPass::CreateResources(const ComPtr<ID3D12Device14>& device)
{
    ReleaseResources();

    CD3DX12_HEAP_PROPERTIES uploadHeap(D3D12_HEAP_TYPE_UPLOAD);
    CD3DX12_RESOURCE_DESC constantBufferDesc = CD3DX12_RESOURCE_DESC::Buffer(IE_AlignUp(sizeof(SkyMotionPassConstants), 256));
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        IE_Check(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &constantBufferDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_ConstantBuffers[i])));
        SetD3D12ObjectNamef(m_ConstantBuffers[i], L"Sky Motion Constants Frame %u", i);
        IE_Check(m_ConstantBuffers[i]->Map(0, nullptr, reinterpret_cast<void**>(&m_MappedConstants[i])));
    }
}

void SkyMotionPass::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines)
{
    Shader::ReloadOrCreate(m_Shader, IE_SHADER_TYPE_PIXEL, "systems/sky/sky_motion.ps.hlsl", globalDefines);
    PipelineHelpers::CreateFullscreenGraphicsPipeline(device, m_Shader, DXGI_FORMAT_R16G16_FLOAT, m_RootSignature, m_PipelineState);
}

void SkyMotionPass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const u32 frameInFlightIndex, const Camera::FrameData& cameraFrameData,
                         const D3D12_CPU_DESCRIPTOR_HANDLE motionVectorRtv, GpuResource& motionVector, const u32 depthSrvIndex, const BindlessHeaps& bindlessHeaps)
{
    IE_Assert(frameInFlightIndex < IE_Constants::frameInFlightCount);
    IE_Assert(m_MappedConstants[frameInFlightIndex] != nullptr);

    GPU_MARKER_BEGIN(cmd, gpuTimers, "Sky Motion Vectors");
    {
        motionVector.Transition(cmd, D3D12_RESOURCE_STATE_RENDER_TARGET);

        SkyMotionPassConstants constants;
        constants.depthTextureIndex = depthSrvIndex;
        constants._pad0 = 0u;
        constants._pad1 = 0u;
        constants._pad2 = 0u;
        constants.invView = cameraFrameData.invView;
        constants.prevView = cameraFrameData.prevView;
        constants.projectionNoJitter = cameraFrameData.projectionNoJitter;
        constants.prevProjectionNoJitter = cameraFrameData.prevProjectionNoJitter;
        std::memcpy(m_MappedConstants[frameInFlightIndex], &constants, sizeof(constants));

        cmd->OMSetRenderTargets(1, &motionVectorRtv, false, nullptr);
        cmd->SetPipelineState(m_PipelineState.Get());
        cmd->SetDescriptorHeaps(bindlessHeaps.GetDescriptorHeaps().size(), bindlessHeaps.GetDescriptorHeaps().data());
        cmd->SetGraphicsRootSignature(m_RootSignature.Get());
        cmd->SetGraphicsRootConstantBufferView(0, m_ConstantBuffers[frameInFlightIndex]->GetGPUVirtualAddress());
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->DrawInstanced(3, 1, 0, 0);

        motionVector.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

void SkyMotionPass::ReleaseResources()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        if (m_ConstantBuffers[i] && m_MappedConstants[i])
        {
            m_ConstantBuffers[i]->Unmap(0, nullptr);
        }
        m_MappedConstants[i] = nullptr;
        m_ConstantBuffers[i].Reset();
    }
}
