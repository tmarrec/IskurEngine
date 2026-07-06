// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/UpscalePass.h"

#include "renderer/core/RenderDevice.h"
#include "renderer/core/Streamline.h"

void UpscalePass::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize)
{
    RenderDevice::Texture2DCreateDesc desc{};
    desc.size = presentSize;
    desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    desc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        desc.SetNamef(L"Upscale Output Frame %u", i);
        renderDevice.CreateTexture2D(bindlessHeaps, m_Outputs[i], desc);
    }
}

void UpscalePass::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        m_Outputs[i].InvalidateDescriptors();
    }
}

void UpscalePass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PassInput& input)
{
    Texture& output = m_Outputs[input.frameInFlightIdx];
    auto ensureOutputState = [&](const D3D12_RESOURCE_STATES desired) {
        if (output.state != desired)
        {
            output.Transition(cmd, desired);
        }
    };

    ensureOutputState(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    if (!Streamline::IsEnabled())
    {
        Texture& colorInput = input.colorInput;
        IE_Assert(colorInput.GetDesc().Width == output.GetDesc().Width);
        IE_Assert(colorInput.GetDesc().Height == output.GetDesc().Height);
        IE_Assert(colorInput.GetDesc().Format == output.GetDesc().Format);

        GPU_MARKER_BEGIN(cmd, gpuTimers, "Upscale Bypass");
        {
            colorInput.Transition(cmd, D3D12_RESOURCE_STATE_COPY_SOURCE);
            output.Transition(cmd, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyResource(output.Get(), colorInput.Get());
            output.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
            colorInput.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        }
        GPU_MARKER_END(cmd, gpuTimers);
        return;
    }

    GPU_MARKER_BEGIN(cmd, gpuTimers, "DLSS RR");
    {
        const RenderTarget& normalRoughnessGuide = input.gbuffer.normal;

        const D3D12_RESOURCE_DESC hdrDesc = input.colorInput.GetDesc();
        const D3D12_RESOURCE_DESC outDesc = output.GetDesc();
        const D3D12_RESOURCE_DESC mvDesc = input.gbuffer.motionVector.GetDesc();
        const D3D12_RESOURCE_DESC diffuseAlbedoDesc = input.diffuseAlbedoGuide.GetDesc();
        const D3D12_RESOURCE_DESC specularAlbedoDesc = input.specularAlbedoGuide.GetDesc();
        const D3D12_RESOURCE_DESC normalRoughnessDesc = normalRoughnessGuide.GetDesc();
        const D3D12_RESOURCE_DESC specularHitDistanceDesc = input.specularHitDistance.GetDesc();

        DLSS::EvaluateDesc d;
        d.cmd = cmd.Get();
        d.colorIn = input.colorInput.Get();
        d.colorOut = output.Get();
        d.depth = input.depth.Get();
        d.motionVectors = input.gbuffer.motionVector.Get();
        d.exposure = input.exposure.Get();
        d.diffuseAlbedo = input.diffuseAlbedoGuide.Get();
        d.specularAlbedo = input.specularAlbedoGuide.Get();
        d.normalRoughness = normalRoughnessGuide.Get();
        d.specularHitDistance = input.specularHitDistance.Get();

        d.colorInFormat = hdrDesc.Format;
        d.colorOutFormat = outDesc.Format;
        d.depthFormat = input.depth.GetDesc().Format;
        d.motionVectorsFormat = mvDesc.Format;
        d.exposureFormat = input.exposure.GetDesc().Format;
        d.diffuseAlbedoFormat = diffuseAlbedoDesc.Format;
        d.specularAlbedoFormat = specularAlbedoDesc.Format;
        d.normalRoughnessFormat = normalRoughnessDesc.Format;
        d.specularHitDistanceFormat = specularHitDistanceDesc.Format;

        d.colorInState = input.colorInput.state;
        d.colorOutState = output.state;
        d.depthState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        d.motionVectorsState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        d.exposureState = input.exposure.state;
        d.diffuseAlbedoState = input.diffuseAlbedoGuide.state;
        d.specularAlbedoState = input.specularAlbedoGuide.state;
        d.normalRoughnessState = normalRoughnessGuide.state;
        d.specularHitDistanceState = input.specularHitDistance.state;

        d.renderWidth = input.renderSize.x;
        d.renderHeight = input.renderSize.y;
        d.outputWidth = input.presentSize.x;
        d.outputHeight = input.presentSize.y;
        d.streamlineFrameIndex = input.streamlineFrameIndex;
        d.mode = input.mode;
        d.invView = input.invView;

        DLSS::Evaluate(d);
    }
    GPU_MARKER_END(cmd, gpuTimers);

    output.UavBarrier(cmd);
    ensureOutputState(D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
}

Texture& UpscalePass::GetOutputTexture(const u32 frameInFlightIdx)
{
    return m_Outputs[frameInFlightIdx];
}

const Texture& UpscalePass::GetOutputTexture(const u32 frameInFlightIdx) const
{
    return m_Outputs[frameInFlightIdx];
}
