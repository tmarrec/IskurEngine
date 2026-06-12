// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/DepthPrePass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/passes/MeshPassHelpers.h"

void DepthPrePass::CreateResources(RenderDevice& renderDevice, const XMUINT2& renderSize)
{
    const ComPtr<ID3D12Device14>& device = renderDevice.GetDevice();
    const ComPtr<D3D12MA::Allocator>& allocator = renderDevice.GetAllocator();

    D3D12_DESCRIPTOR_HEAP_DESC descriptorDsvHeapDesc{};
    descriptorDsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    descriptorDsvHeapDesc.NumDescriptors = IE_Constants::frameInFlightCount;
    IE_Check(device->CreateDescriptorHeap(&descriptorDsvHeapDesc, IID_PPV_ARGS(&m_DsvHeap)));
    IE_Check(m_DsvHeap->SetName(L"Depth/Stencil : Heap"));
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
        dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        D3D12_CLEAR_VALUE clearValue{};
        clearValue.Format = DXGI_FORMAT_D32_FLOAT;
        clearValue.DepthStencil.Depth = 0.0f;

        D3D12_RESOURCE_DESC resourceDesc = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R32_TYPELESS, renderSize.x, renderSize.y, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        D3D12MA::ALLOCATION_DESC allocDesc{};
        allocDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;

        IE_Check(allocator->CreateResource(&allocDesc, &resourceDesc, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clearValue,
                                           m_Dsvs[i].allocation.ReleaseAndGetAddressOf(), IID_PPV_ARGS(&m_Dsvs[i].resource)));
        m_Dsvs[i].state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        m_Dsvs[i].SetNamef(L"Depth/Stencil Frame %u", i);

        m_Dsvs[i].dsv = m_DsvHeap->GetCPUDescriptorHandleForHeapStart();
        m_Dsvs[i].dsv.ptr += i * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

        device->CreateDepthStencilView(m_Dsvs[i].Get(), &dsvDesc, m_Dsvs[i].dsv);
    }
}

void DepthPrePass::CreateDepthSRVs(BindlessHeaps& bindlessHeaps)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC depthSrvDesc{};
    depthSrvDesc.Format = DXGI_FORMAT_R32_FLOAT;
    depthSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    depthSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    depthSrvDesc.Texture2D.MipLevels = 1;
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        bindlessHeaps.FreeCbvSrvUav(m_Dsvs[i].srvIndex);
        m_Dsvs[i].srvIndex = bindlessHeaps.CreateSRV(m_Dsvs[i].resource, depthSrvDesc);
    }
}

void DepthPrePass::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines, const SharedPtr<Shader>& amplificationShader)
{
    IE_Assert(amplificationShader && amplificationShader->IsValid());
    Shader::ReloadOrCreate(m_OpaqueMeshShader, IE_SHADER_TYPE_MESH, "systems/depth/depth_pre_opaque.ms.hlsl", globalDefines);
    Shader::ReloadOrCreate(m_AlphaTestMeshShader, IE_SHADER_TYPE_MESH, "systems/depth/depth_pre_alpha_test.ms.hlsl", globalDefines);

    CD3DX12_DEPTH_STENCIL_DESC ds(D3D12_DEFAULT);
    ds.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;

    {
        m_OpaqueRootSig = m_OpaqueMeshShader->GetOrCreateRootSignature(device);

        D3DX12_MESH_SHADER_PIPELINE_STATE_DESC depthDesc{};
        depthDesc.pRootSignature = m_OpaqueRootSig.Get();
        depthDesc.AS = amplificationShader->GetBytecode();
        depthDesc.MS = m_OpaqueMeshShader->GetBytecode();
        depthDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        depthDesc.SampleMask = UINT_MAX;
        depthDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        depthDesc.DepthStencilState = ds;
        depthDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        depthDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        depthDesc.SampleDesc = DefaultSampleDesc();

        CD3DX12_PIPELINE_MESH_STATE_STREAM depthStream(depthDesc);
        D3D12_PIPELINE_STATE_STREAM_DESC depthStreamDesc{sizeof(depthStream), &depthStream};
        IE_Check(device->CreatePipelineState(&depthStreamDesc, IID_PPV_ARGS(&m_OpaquePSO[CullMode_Back])));

        D3DX12_MESH_SHADER_PIPELINE_STATE_DESC depthDescNoCull = depthDesc;
        auto rastNoCull = depthDescNoCull.RasterizerState;
        rastNoCull.CullMode = D3D12_CULL_MODE_NONE;
        depthDescNoCull.RasterizerState = rastNoCull;

        CD3DX12_PIPELINE_MESH_STATE_STREAM streamNoCull(depthDescNoCull);
        D3D12_PIPELINE_STATE_STREAM_DESC streamDescNoCull{sizeof(streamNoCull), &streamNoCull};
        IE_Check(device->CreatePipelineState(&streamDescNoCull, IID_PPV_ARGS(&m_OpaquePSO[CullMode_None])));
    }

    {
        Shader::ReloadOrCreate(m_AlphaTestShader, IE_SHADER_TYPE_PIXEL, "systems/gbuffer/gbuffer_alpha_test.ps.hlsl", globalDefines);

        m_AlphaTestRootSig = m_AlphaTestShader->GetOrCreateRootSignature(device);

        D3DX12_MESH_SHADER_PIPELINE_STATE_DESC depthDesc{};
        depthDesc.pRootSignature = m_AlphaTestRootSig.Get();
        depthDesc.AS = amplificationShader->GetBytecode();
        depthDesc.MS = m_AlphaTestMeshShader->GetBytecode();
        depthDesc.PS = m_AlphaTestShader->GetBytecode();
        depthDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        depthDesc.SampleMask = UINT_MAX;
        depthDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        depthDesc.DepthStencilState = ds;
        depthDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        depthDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        depthDesc.SampleDesc = DefaultSampleDesc();

        CD3DX12_PIPELINE_MESH_STATE_STREAM depthStream(depthDesc);
        D3D12_PIPELINE_STATE_STREAM_DESC depthStreamDesc{sizeof(depthStream), &depthStream};
        IE_Check(device->CreatePipelineState(&depthStreamDesc, IID_PPV_ARGS(&m_AlphaTestPSO[CullMode_Back])));

        D3DX12_MESH_SHADER_PIPELINE_STATE_DESC depthDescNoCull = depthDesc;
        auto rastNoCull = depthDescNoCull.RasterizerState;
        rastNoCull.CullMode = D3D12_CULL_MODE_NONE;
        depthDescNoCull.RasterizerState = rastNoCull;

        CD3DX12_PIPELINE_MESH_STATE_STREAM streamNoCull(depthDescNoCull);
        D3D12_PIPELINE_STATE_STREAM_DESC streamDescNoCull{sizeof(streamNoCull), &streamNoCull};
        IE_Check(device->CreatePipelineState(&streamDescNoCull, IID_PPV_ARGS(&m_AlphaTestPSO[CullMode_None])));
    }
}

void DepthPrePass::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        m_Dsvs[i].InvalidateSrv();
    }
}

void DepthPrePass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PrimitiveBuckets& primitiveBuckets, const Vector<Primitive>& primitives, const u32 frameInFlightIdx,
                        const D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuAddress)
{
    DepthTexture& depth = m_Dsvs[frameInFlightIdx];
    depth.Transition(cmd, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    cmd->OMSetRenderTargets(0, nullptr, false, &depth.dsv);
    cmd->ClearDepthStencilView(depth.dsv, D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);

    const Vector<PrimitiveRenderData>& opaqueBack = primitiveBuckets[AlphaMode_Opaque][CullMode_Back];
    const Vector<PrimitiveRenderData>& opaqueNone = primitiveBuckets[AlphaMode_Opaque][CullMode_None];
    const Vector<PrimitiveRenderData>& maskedBack = primitiveBuckets[AlphaMode_Mask][CullMode_Back];
    const Vector<PrimitiveRenderData>& maskedNone = primitiveBuckets[AlphaMode_Mask][CullMode_None];

    if (!opaqueBack.empty() || !opaqueNone.empty())
    {
        GPU_MARKER_BEGIN(cmd, gpuTimers, "Depth Prepass - Opaque");
        {
            cmd->SetGraphicsRootSignature(m_OpaqueRootSig.Get());
            cmd->SetGraphicsRootConstantBufferView(1, frameCbGpuAddress);
            if (!opaqueBack.empty())
            {
                cmd->SetPipelineState(m_OpaquePSO[CullMode_Back].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, opaqueBack);
            }
            if (!opaqueNone.empty())
            {
                cmd->SetPipelineState(m_OpaquePSO[CullMode_None].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, opaqueNone);
            }
        }
        GPU_MARKER_END(cmd, gpuTimers);
    }

    if (!maskedBack.empty() || !maskedNone.empty())
    {
        GPU_MARKER_BEGIN(cmd, gpuTimers, "Depth Prepass - Alpha Tested");
        {
            cmd->SetGraphicsRootSignature(m_AlphaTestRootSig.Get());
            cmd->SetGraphicsRootConstantBufferView(1, frameCbGpuAddress);
            if (!maskedBack.empty())
            {
                cmd->SetPipelineState(m_AlphaTestPSO[CullMode_Back].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, maskedBack);
            }
            if (!maskedNone.empty())
            {
                cmd->SetPipelineState(m_AlphaTestPSO[CullMode_None].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, maskedNone);
            }
        }
        GPU_MARKER_END(cmd, gpuTimers);
    }

    depth.Transition(cmd, D3D12_RESOURCE_STATE_DEPTH_READ);
}

DepthTexture& DepthPrePass::GetDepthTexture(const u32 frameInFlightIdx)
{
    return m_Dsvs[frameInFlightIdx];
}

const DepthTexture& DepthPrePass::GetDepthTexture(const u32 frameInFlightIdx) const
{
    return m_Dsvs[frameInFlightIdx];
}
