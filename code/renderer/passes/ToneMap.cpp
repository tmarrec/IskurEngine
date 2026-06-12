// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/ToneMap.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/RuntimeState.h"
#include "shaders/CPUGPU.h"

void ToneMap::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize)
{
    const ComPtr<ID3D12Device14>& device = renderDevice.GetDevice();
    const ComPtr<IDXGISwapChain4>& swapchain = renderDevice.GetSwapchain();

    D3D12_DESCRIPTOR_HEAP_DESC backBufferRtvHeapDesc{};
    backBufferRtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    backBufferRtvHeapDesc.NumDescriptors = IE_Constants::frameInFlightCount;
    IE_Check(device->CreateDescriptorHeap(&backBufferRtvHeapDesc, IID_PPV_ARGS(&m_BackBufferRtvHeap)));
    IE_Check(m_BackBufferRtvHeap->SetName(L"Back Buffer : Heap"));

    D3D12_RENDER_TARGET_VIEW_DESC backBufferRtvDesc{};
    backBufferRtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    backBufferRtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        IE_Check(swapchain->GetBuffer(i, IID_PPV_ARGS(&m_BackBufferRt[i].resource)));
        m_BackBufferRt[i].state = D3D12_RESOURCE_STATE_PRESENT;
        m_BackBufferRt[i].SetNamef(L"Back Buffer Frame %u", i);

        m_BackBufferRt[i].rtv = m_BackBufferRtvHeap->GetCPUDescriptorHandleForHeapStart();
        m_BackBufferRt[i].rtv.ptr += i * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        device->CreateRenderTargetView(m_BackBufferRt[i].Get(), &backBufferRtvDesc, m_BackBufferRt[i].rtv);
    }

    auto createPresentSizedRenderTargets = [&](Array<RenderTarget, IE_Constants::frameInFlightCount>& targets, ComPtr<ID3D12DescriptorHeap>& rtvHeap, const wchar_t* heapName,
                                               const wchar_t* resourceName, const FLOAT clearColor[4]) {
        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvHeapDesc.NumDescriptors = IE_Constants::frameInFlightCount;
        IE_Check(device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap)));
        IE_Check(rtvHeap->SetName(heapName));

        D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
        {
            RenderDevice::RenderTarget2DCreateDesc desc{};
            desc.size = presentSize;
            desc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.rtv = rtv;
            desc.SetNamef(L"%ls Frame %u", resourceName, i);
            desc.clearColor = clearColor;
            renderDevice.CreateRenderTarget2D(bindlessHeaps, targets[i], desc);

            rtv.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        }
    };

    constexpr FLOAT hudlessClearColor[4] = {0.06f, 0.07f, 0.08f, 1.0f};
    createPresentSizedRenderTargets(m_SdrRt, m_RtvHeap, L"Hudless Color Target : Heap", L"Hudless Color Target", hudlessClearColor);

    constexpr FLOAT uiClearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    createPresentSizedRenderTargets(m_UiRt, m_UiRtvHeap, L"UI Color Target : Heap", L"UI Color Target", uiClearColor);
}

void ToneMap::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines)
{
    Shader::ReloadOrCreate(m_PxShader, IE_SHADER_TYPE_PIXEL, "systems/post/tonemap.ps.hlsl", globalDefines);
    Shader::ReloadOrCreate(m_ComposePxShader, IE_SHADER_TYPE_PIXEL, "systems/post/present_composite.ps.hlsl", globalDefines);
    PipelineHelpers::CreateFullscreenGraphicsPipeline(device, m_PxShader, DXGI_FORMAT_R8G8B8A8_UNORM, m_RootSig, m_Pso);
    PipelineHelpers::CreateFullscreenGraphicsPipeline(device, m_ComposePxShader, DXGI_FORMAT_R8G8B8A8_UNORM, m_ComposeRootSig, m_ComposePso);
}

void ToneMap::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        m_SdrRt[i].InvalidateSrv();
        m_UiRt[i].InvalidateSrv();
    }
}

void ToneMap::PassToneMapping(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const ToneMappingPassInput& input)
{
    GPU_MARKER_BEGIN(cmd, gpuTimers, "Tone Mapping");
    {
        m_SdrRt[input.frameInFlightIdx].Transition(cmd, D3D12_RESOURCE_STATE_RENDER_TARGET);

        TonemapConstants t;
        t.srvIndex = input.sourceTextureIndex;
        t.samplerIndex = input.samplerIndex;
        t.bloomTextureIndex = input.bloomTextureIndex;
        t.exposureTextureIndex = input.exposureTextureIndex;
        t.contrast = g_Settings.toneMappingContrast;
        t.saturation = g_Settings.toneMappingSaturation;
        t.bloomIntensity = g_Settings.bloomEnabled ? g_Settings.bloomIntensity : 0.0f;

        cmd->RSSetViewports(1, &input.viewport);
        cmd->RSSetScissorRects(1, &input.rect);
        cmd->OMSetRenderTargets(1, &m_SdrRt[input.frameInFlightIdx].rtv, false, nullptr);
        cmd->SetPipelineState(m_Pso.Get());
        cmd->SetDescriptorHeaps(bindlessHeaps.GetDescriptorHeaps().size(), bindlessHeaps.GetDescriptorHeaps().data());
        cmd->SetGraphicsRootSignature(m_RootSig.Get());
        cmd->SetGraphicsRoot32BitConstants(0, sizeof(t) / sizeof(u32), &t, 0);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->DrawInstanced(3, 1, 0, 0);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

void ToneMap::PassPresentComposite(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PresentCompositePassInput& input)
{
    GPU_MARKER_BEGIN(cmd, gpuTimers, "Present Composite");
    {
        RenderTarget& hudlessRt = m_SdrRt[input.frameInFlightIdx];
        RenderTarget& uiRt = m_UiRt[input.frameInFlightIdx];
        RenderTarget& backBufferRt = m_BackBufferRt[input.frameInFlightIdx];

        hudlessRt.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        uiRt.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        backBufferRt.Transition(cmd, D3D12_RESOURCE_STATE_RENDER_TARGET);

        PresentCompositeConstants constants;
        constants.hudlessTextureIndex = hudlessRt.srvIndex;
        constants.uiTextureIndex = uiRt.srvIndex;
        constants.samplerIndex = input.samplerIndex;

        cmd->RSSetViewports(1, &input.viewport);
        cmd->RSSetScissorRects(1, &input.rect);
        cmd->OMSetRenderTargets(1, &backBufferRt.rtv, false, nullptr);
        cmd->SetPipelineState(m_ComposePso.Get());
        cmd->SetDescriptorHeaps(bindlessHeaps.GetDescriptorHeaps().size(), bindlessHeaps.GetDescriptorHeaps().data());
        cmd->SetGraphicsRootSignature(m_ComposeRootSig.Get());
        cmd->SetGraphicsRoot32BitConstants(0, sizeof(constants) / sizeof(u32), &constants, 0);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->DrawInstanced(3, 1, 0, 0);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

RenderTarget& ToneMap::GetHudlessRenderTarget(const u32 frameInFlightIdx)
{
    return m_SdrRt[frameInFlightIdx];
}

RenderTarget& ToneMap::GetUiRenderTarget(const u32 frameInFlightIdx)
{
    return m_UiRt[frameInFlightIdx];
}

RenderTarget& ToneMap::GetBackBufferRenderTarget(const u32 frameInFlightIdx)
{
    return m_BackBufferRt[frameInFlightIdx];
}

const RenderTarget& ToneMap::GetHudlessRenderTarget(const u32 frameInFlightIdx) const
{
    return m_SdrRt[frameInFlightIdx];
}

const RenderTarget& ToneMap::GetUiRenderTarget(const u32 frameInFlightIdx) const
{
    return m_UiRt[frameInFlightIdx];
}

const RenderTarget& ToneMap::GetBackBufferRenderTarget(const u32 frameInFlightIdx) const
{
    return m_BackBufferRt[frameInFlightIdx];
}
