// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/Raytracing.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/RuntimeState.h"
#include "renderer/scene/SceneLoader.h"

#include <chrono>

namespace
{
void RequireOpacityMicromapSupport(const ComPtr<ID3D12Device14>& device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5;
    IE_Check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)));
    if (options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_2)
    {
        IE_LogFatal("Opacity micromaps are mandatory but the device only supports DXR tier {}.", static_cast<u32>(options5.RaytracingTier));
        IE_Assert(false);
    }
}

} // namespace

Raytracing::Raytracing(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps) : m_RenderDevice(renderDevice), m_BindlessHeaps(bindlessHeaps)
{
}

SharedPtr<Buffer> Raytracing::CreateBuffer(ID3D12GraphicsCommandList7* cmd, const BufferCreateDesc& createDesc)
{
    return m_RenderDevice.CreateBuffer(m_BindlessHeaps, cmd, createDesc);
}

void Raytracing::Init(ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives, const Vector<RTInstance>& instances)
{
    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] Raytracing {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();
    if (g_Settings.rtOmmsEnabled)
    {
        RequireOpacityMicromapSupport(device);
    }
    IE_Assert(primitives.size() == loadedPrimitives.size());
    logStep("validate device and inputs");

    Vector<RTPrimInfo> primInfos(primitives.size());
    CreateBottomLevelAccelerationStructures(cmd, primitives, loadedPrimitives, primInfos);
    logStep("record BLAS and opacity micromaps");

    CreateRTPrimInfoBuffer(cmd, primInfos);
    logStep("create primitive info buffer");

    CreateTopLevelAccelerationStructure(cmd, primitives, instances);
    logStep("record TLAS");

    IE_LogInfo("[Scene Timing] Raytracing init total: {:.3f} ms", std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

void Raytracing::ReleaseBuildResources()
{
    m_BlasScratch.reset();
    m_OmmIndices.reset();
    m_OmmDescs.reset();
    m_OmmData.reset();
    m_OmmScratch.reset();
}

u32 Raytracing::GetTlasSrvIndex() const
{
    IE_Assert(m_TlasSrvIndex != UINT_MAX);
    return m_TlasSrvIndex;
}

u32 Raytracing::GetRTPrimInfoBufferSrvIndex() const
{
    IE_Assert(m_RTPrimInfoBuffer != nullptr);
    return m_RTPrimInfoBuffer->srvIndex;
}
