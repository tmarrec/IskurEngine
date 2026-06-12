// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/Bloom.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/RuntimeState.h"
#include "shaders/CPUGPU.h"

void Bloom::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& presentSize)
{
    constexpr u32 kMinBloomMipCount = 2u;

    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        for (u32 mip = 0; mip < kMaxMipCount; ++mip)
        {
            ReleaseTextureDescriptors(bindlessHeaps, m_DownChain[i][mip]);
            ReleaseTextureDescriptors(bindlessHeaps, m_UpChain[i][mip]);
        }
    }

    m_MipCount = 0;
    u32 width = (presentSize.x > 1u) ? (presentSize.x / 2u) : 1u;
    u32 height = (presentSize.y > 1u) ? (presentSize.y / 2u) : 1u;
    for (u32 mip = 0; mip < kMaxMipCount; ++mip)
    {
        m_MipSizes[mip] = XMUINT2(width, height);
        m_MipCount = mip + 1u;
        if (width == 1u && height == 1u && m_MipCount >= kMinBloomMipCount)
        {
            break;
        }
        width = (width > 1u) ? (width / 2u) : 1u;
        height = (height > 1u) ? (height / 2u) : 1u;
    }

    RenderDevice::Texture2DCreateDesc desc{};
    desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    desc.createUAV = true;

    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        for (u32 mip = 0; mip < m_MipCount; ++mip)
        {
            desc.size = m_MipSizes[mip];
            desc.SetNamef(L"Bloom Down Frame %u Mip %u", i, mip);
            renderDevice.CreateTexture2D(bindlessHeaps, m_DownChain[i][mip], desc);

            desc.SetNamef(L"Bloom Up Frame %u Mip %u", i, mip);
            renderDevice.CreateTexture2D(bindlessHeaps, m_UpChain[i][mip], desc);
        }
    }
}

void Bloom::CreatePipelines(const ComPtr<ID3D12Device14>& device, const Vector<String>& globalDefines)
{
    Shader::ReloadOrCreate(m_DownsampleCs, IE_SHADER_TYPE_COMPUTE, "systems/post/bloom_extract.cs.hlsl", globalDefines);
    PipelineHelpers::CreateComputePipeline(device, m_DownsampleCs, m_DownsampleRootSig, m_DownsamplePso);

    Shader::ReloadOrCreate(m_UpsampleCs, IE_SHADER_TYPE_COMPUTE, "systems/post/bloom_blur.cs.hlsl", globalDefines);
    PipelineHelpers::CreateComputePipeline(device, m_UpsampleCs, m_UpsampleRootSig, m_UpsamplePso);
}

void Bloom::InvalidateDescriptorIndices()
{
    for (u32 i = 0; i < IE_Constants::frameInFlightCount; ++i)
    {
        for (u32 mip = 0; mip < kMaxMipCount; ++mip)
        {
            m_DownChain[i][mip].InvalidateDescriptors();
            m_UpChain[i][mip].InvalidateDescriptors();
        }
    }
}

void Bloom::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input)
{
    if (!g_Settings.bloomEnabled || g_Settings.bloomIntensity <= 0.0f)
    {
        return;
    }

    input.source.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

    auto dispatchForMip = [&](u32 mip) { return XMUINT2(IE_DivRoundUp(m_MipSizes[mip].x, 8u), IE_DivRoundUp(m_MipSizes[mip].y, 8u)); };

    GPU_MARKER_BEGIN(cmd, gpuTimers, "Bloom");
    {
        cmd->SetDescriptorHeaps(bindlessHeaps.GetDescriptorHeaps().size(), bindlessHeaps.GetDescriptorHeaps().data());

        cmd->SetComputeRootSignature(m_DownsampleRootSig.Get());
        cmd->SetPipelineState(m_DownsamplePso.Get());
        for (u32 mip = 0; mip < m_MipCount; ++mip)
        {
            Texture& dst = m_DownChain[input.frameInFlightIdx][mip];

            BloomDownsampleConstants c;
            c.inputTextureIndex = (mip == 0u) ? input.sourceSrvIndex : m_DownChain[input.frameInFlightIdx][mip - 1u].srvIndex;
            c.outputTextureIndex = dst.uavIndex;
            c.samplerIndex = input.samplerIndex;
            c.applyThreshold = (mip == 0u) ? 1u : 0u;
            c.threshold = g_Settings.bloomThreshold;
            c.softKnee = g_Settings.bloomSoftKnee;

            const XMUINT2 dispatch = dispatchForMip(mip);
            dst.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRoot32BitConstants(0, sizeof(c) / sizeof(u32), &c, 0);
            cmd->Dispatch(dispatch.x, dispatch.y, 1);
            dst.UavBarrier(cmd);
            dst.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        }

        cmd->SetComputeRootSignature(m_UpsampleRootSig.Get());
        cmd->SetPipelineState(m_UpsamplePso.Get());
        for (i32 mip = static_cast<i32>(m_MipCount) - 2; mip >= 0; --mip)
        {
            Texture& dst = m_UpChain[input.frameInFlightIdx][mip];

            BloomUpsampleConstants c;
            c.baseTextureIndex = m_DownChain[input.frameInFlightIdx][mip].srvIndex;
            c.bloomTextureIndex = (mip == static_cast<i32>(m_MipCount) - 2) ? m_DownChain[input.frameInFlightIdx][mip + 1].srvIndex : m_UpChain[input.frameInFlightIdx][mip + 1].srvIndex;
            c.outputTextureIndex = dst.uavIndex;
            c.samplerIndex = input.samplerIndex;

            const XMUINT2 dispatch = dispatchForMip(static_cast<u32>(mip));
            dst.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRoot32BitConstants(0, sizeof(c) / sizeof(u32), &c, 0);
            cmd->Dispatch(dispatch.x, dispatch.y, 1);
            dst.UavBarrier(cmd);
            dst.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        }
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

const Texture& Bloom::GetOutputTexture(const u32 frameInFlightIdx) const
{
    return m_UpChain[frameInFlightIdx][0];
}
