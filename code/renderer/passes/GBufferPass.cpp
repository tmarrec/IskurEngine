// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/GBufferPass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/passes/MeshPassHelpers.h"

void GBufferPass::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize)
{
    const ComPtr<ID3D12Device14>& device = renderDevice.GetDevice();
    constexpr FLOAT clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        GBuffer& gbuffer = m_GBuffers[i];
        const Array<RenderTarget*, GBuffer::targetCount> targets = gbuffer.GetTargets();

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = GBuffer::targetCount;
        IE_Check(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&gbuffer.rtvHeap)));
        SetD3D12ObjectNamef(gbuffer.rtvHeap, L"GBuffer RTV Heap Frame %u", i);

        D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = gbuffer.rtvHeap->GetCPUDescriptorHandleForHeapStart();

        for (u32 t = 0; t < GBuffer::targetCount; ++t)
        {
            RenderDevice::RenderTarget2DCreateDesc desc{};
            desc.size = renderSize;
            desc.format = GBuffer::targetFormats[t];
            desc.rtv = rtvHandle;
            desc.SetNamef(L"%ls Frame %u", GBuffer::targetNames[t], i);
            desc.clearColor = clearColor;
            renderDevice.CreateRenderTarget2D(bindlessHeaps, *targets[t], desc);

            rtvHandle.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        }
    }
}

void GBufferPass::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines, const SharedPtr<Shader>& amplificationShader)
{
    IE_Assert(amplificationShader && amplificationShader->IsValid());
    Shader::ReloadOrCreate(m_MeshShader, IE_SHADER_TYPE_MESH, "systems/gbuffer/gbuffer.ms.hlsl", globalDefines);
    Shader::ReloadOrCreate(m_PixelShaders[AlphaMode_Opaque], IE_SHADER_TYPE_PIXEL, "systems/gbuffer/gbuffer.ps.hlsl", globalDefines);

    Vector<String> blendDefines = globalDefines;
    blendDefines.push_back("ENABLE_BLEND");
    Shader::ReloadOrCreate(m_PixelShaders[AlphaMode_Blend], IE_SHADER_TYPE_PIXEL, "systems/gbuffer/gbuffer.ps.hlsl", blendDefines);

    Vector<String> maskDefines = globalDefines;
    maskDefines.push_back("ENABLE_ALPHA_TEST");
    Shader::ReloadOrCreate(m_PixelShaders[AlphaMode_Mask], IE_SHADER_TYPE_PIXEL, "systems/gbuffer/gbuffer.ps.hlsl", maskDefines);

    for (AlphaMode alphaMode = AlphaMode_Opaque; alphaMode < AlphaMode_Count; alphaMode = static_cast<AlphaMode>(alphaMode + 1))
    {
        m_RootSigs[alphaMode] = m_MeshShader->GetOrCreateRootSignature(device);

        CD3DX12_DEPTH_STENCIL_DESC ds(D3D12_DEFAULT);
        ds.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
        ds.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

        D3DX12_MESH_SHADER_PIPELINE_STATE_DESC msDesc{};
        msDesc.pRootSignature = m_RootSigs[alphaMode].Get();
        msDesc.AS = amplificationShader->GetBytecode();
        msDesc.MS = m_MeshShader->GetBytecode();
        msDesc.PS = m_PixelShaders[alphaMode]->GetBytecode();
        msDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        msDesc.SampleMask = UINT_MAX;
        msDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        msDesc.DepthStencilState = ds;
        msDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        msDesc.NumRenderTargets = GBuffer::targetCount;
        msDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        msDesc.SampleDesc = DefaultSampleDesc();
        for (u32 i = 0; i < GBuffer::targetCount; ++i)
        {
            msDesc.RTVFormats[i] = GBuffer::targetFormats[i];
        }

        {
            CD3DX12_PIPELINE_MESH_STATE_STREAM stream(msDesc);
            D3D12_PIPELINE_STATE_STREAM_DESC desc{sizeof(stream), &stream};
            IE_Check(device->CreatePipelineState(&desc, IID_PPV_ARGS(&m_Psos[alphaMode][CullMode_Back])));
        }

        {
            D3DX12_MESH_SHADER_PIPELINE_STATE_DESC noCull = msDesc;
            D3D12_RASTERIZER_DESC rast = noCull.RasterizerState;
            rast.CullMode = D3D12_CULL_MODE_NONE;
            noCull.RasterizerState = rast;

            CD3DX12_PIPELINE_MESH_STATE_STREAM stream(noCull);
            D3D12_PIPELINE_STATE_STREAM_DESC desc{sizeof(stream), &stream};
            IE_Check(device->CreatePipelineState(&desc, IID_PPV_ARGS(&m_Psos[alphaMode][CullMode_None])));
        }
    }
}

void GBufferPass::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        m_GBuffers[i].InvalidateSrvIndices();
    }
}

void GBufferPass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PrimitiveBuckets& primitiveBuckets,
                       const Vector<Primitive>& primitives, DepthTexture& depth, const u32 frameInFlightIdx, const D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuAddress)
{
    GBuffer& gbuffer = m_GBuffers[frameInFlightIdx];

    auto transitionGBuffer = [&](D3D12_RESOURCE_STATES to) {
        gbuffer.albedo.Transition(cmd, to);
        gbuffer.normal.Transition(cmd, to);
        gbuffer.normalGeo.Transition(cmd, to);
        gbuffer.material.Transition(cmd, to);
        gbuffer.motionVector.Transition(cmd, to);
        gbuffer.ao.Transition(cmd, to);
        gbuffer.emissive.Transition(cmd, to);
    };

    transitionGBuffer(D3D12_RESOURCE_STATE_RENDER_TARGET);

    const Array<ID3D12DescriptorHeap*, 2> descriptorHeaps = bindlessHeaps.GetDescriptorHeaps();
    cmd->SetDescriptorHeaps(descriptorHeaps.size(), descriptorHeaps.data());

    for (AlphaMode alphaMode : {AlphaMode_Opaque, AlphaMode_Mask})
    {
        const Vector<PrimitiveRenderData>& drawBack = primitiveBuckets[alphaMode][CullMode_Back];
        const Vector<PrimitiveRenderData>& drawNone = primitiveBuckets[alphaMode][CullMode_None];
        if (drawBack.empty() && drawNone.empty())
        {
            continue;
        }

        const char* passName = alphaMode == AlphaMode_Opaque ? "GBuffer - Opaque" : "GBuffer - Alpha Tested";
        GPU_MARKER_BEGIN(cmd, gpuTimers, passName);
        {
            cmd->SetGraphicsRootSignature(m_RootSigs[alphaMode].Get());
            const Array<D3D12_CPU_DESCRIPTOR_HANDLE, GBuffer::targetCount> rtvs = gbuffer.GetRtvs();
            cmd->OMSetRenderTargets(GBuffer::targetCount, rtvs.data(), false, &depth.dsv);
            cmd->SetGraphicsRootConstantBufferView(1, frameCbGpuAddress);

            if (!drawBack.empty())
            {
                cmd->SetPipelineState(m_Psos[alphaMode][CullMode_Back].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, drawBack);
            }

            if (!drawNone.empty())
            {
                cmd->SetPipelineState(m_Psos[alphaMode][CullMode_None].Get());
                MeshPassHelpers::DrawPrimitiveRenderData(cmd, primitives, drawNone);
            }
        }
        GPU_MARKER_END(cmd, gpuTimers);
    }

    transitionGBuffer(D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

    depth.Transition(cmd, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

GBuffer& GBufferPass::GetGBuffer(const u32 frameInFlightIdx)
{
    return m_GBuffers[frameInFlightIdx];
}

const GBuffer& GBufferPass::GetGBuffer(const u32 frameInFlightIdx) const
{
    return m_GBuffers[frameInFlightIdx];
}
