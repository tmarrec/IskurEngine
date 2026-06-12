// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/Raytracing.h"

#include "renderer/core/RenderDevice.h"
#include "renderer/scene/SceneLoader.h"

namespace
{
u64 AlignOpacityMicromapOffset(u64 value)
{
    constexpr u64 alignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    return (value + alignment - 1u) / alignment * alignment;
}

D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT ToD3D12OpacityMicromapFormat(const u32 format)
{
    switch (format)
    {
    case 2:
        return D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_2_STATE;
    case 4:
        return D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE;
    default:
        IE_LogFatal("Unsupported serialized OMM format {}.", format);
        IE_Assert(false);
        return D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE;
    }
}

Vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> BuildOpacityMicromapHistogram(const LoadedPrimitive& prim)
{
    constexpr u32 kMaxSubdivLevel = D3D12_RAYTRACING_OPACITY_MICROMAP_OC1_MAX_SUBDIVISION_LEVEL;
    Vector<u32> counts(kMaxSubdivLevel + 1u, 0u);
    for (u32 i = 0; i < prim.ommDescCount; ++i)
    {
        IE_Assert(prim.ommDescs[i].subdivisionLevel <= kMaxSubdivLevel);
        counts[prim.ommDescs[i].subdivisionLevel] += 1u;
    }

    Vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> histogram;
    for (u32 level = 0; level <= kMaxSubdivLevel; ++level)
    {
        if (counts[level] == 0u)
        {
            continue;
        }

        D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY entry;
        entry.Count = counts[level];
        entry.SubdivisionLevel = level;
        entry.Format = ToD3D12OpacityMicromapFormat(prim.ommFormat);
        histogram.push_back(entry);
    }
    return histogram;
}
} // namespace

void Raytracing::CreateOpacityMicromapResources(const ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives)
{
    Vector<i32> ommIndices;
    Vector<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC> ommDescs;
    Vector<u8> ommData;
    bool hasOpacityMicromaps = false;

    for (u32 primIndex = 0; primIndex < primitives.size(); ++primIndex)
    {
        Primitive& prim = primitives[primIndex];
        const LoadedPrimitive& srcPrim = loadedPrimitives[primIndex];
        if (prim.alphaMode == static_cast<u32>(AlphaMode_Opaque))
        {
            continue;
        }

        if (srcPrim.ommFormat == 0u || srcPrim.ommIndexCount != (srcPrim.indexCount / 3u) || srcPrim.ommIndices == nullptr)
        {
            IE_LogFatal("Alpha-tested primitive {} is missing required opacity micromap index data.", primIndex);
            IE_Assert(false);
        }

        prim.ommIndexByteOffset = ommIndices.size() * sizeof(i32);
        ommIndices.insert(ommIndices.end(), srcPrim.ommIndices, srcPrim.ommIndices + srcPrim.ommIndexCount);

        if (srcPrim.ommDescCount == 0u)
        {
            continue;
        }

        IE_Assert(srcPrim.ommDescs != nullptr);
        IE_Assert(srcPrim.ommData != nullptr);
        IE_Assert(srcPrim.ommDataByteCount > 0u);

        prim.ommDescByteOffset = ommDescs.size() * sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC);
        for (u32 i = 0; i < srcPrim.ommDescCount; ++i)
        {
            const IEPack::OpacityMicromapDescRecord& srcDesc = srcPrim.ommDescs[i];
            D3D12_RAYTRACING_OPACITY_MICROMAP_DESC dstDesc;
            dstDesc.ByteOffset = srcDesc.dataByteOffset;
            dstDesc.SubdivisionLevel = static_cast<UINT16>(srcDesc.subdivisionLevel);
            dstDesc.Format = ToD3D12OpacityMicromapFormat(srcPrim.ommFormat);
            ommDescs.push_back(dstDesc);
        }

        prim.ommDataByteOffset = AlignOpacityMicromapOffset(ommData.size());
        ommData.resize(static_cast<size_t>(prim.ommDataByteOffset));
        ommData.insert(ommData.end(), srcPrim.ommData, srcPrim.ommData + srcPrim.ommDataByteCount);
        hasOpacityMicromaps = true;
    }

    if (ommIndices.empty())
    {
        return;
    }

    IE_Assert(ommIndices.size() * sizeof(i32) <= UINT32_MAX);
    BufferCreateDesc inputDesc{};
    inputDesc.heapType = D3D12_HEAP_TYPE_DEFAULT;
    inputDesc.viewKind = BufferCreateDesc::ViewKind::None;
    inputDesc.createSRV = false;
    inputDesc.createUAV = false;
    inputDesc.initialState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    inputDesc.finalState = inputDesc.initialState;
    inputDesc.initialData = ommIndices.data();
    inputDesc.initialDataSize = static_cast<u32>(ommIndices.size() * sizeof(i32));
    inputDesc.sizeInBytes = inputDesc.initialDataSize;
    inputDesc.name = L"Scene OMM Indices";
    m_OmmIndices = CreateBuffer(cmd.Get(), inputDesc);

    if (!hasOpacityMicromaps)
    {
        return;
    }

    IE_Assert(ommDescs.size() * sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC) <= UINT32_MAX);
    inputDesc.initialData = ommDescs.data();
    inputDesc.initialDataSize = static_cast<u32>(ommDescs.size() * sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC));
    inputDesc.sizeInBytes = inputDesc.initialDataSize;
    inputDesc.name = L"Scene OMM Descriptors";
    m_OmmDescs = CreateBuffer(cmd.Get(), inputDesc);

    IE_Assert(ommData.size() <= UINT32_MAX);
    inputDesc.initialData = ommData.data();
    inputDesc.initialDataSize = static_cast<u32>(ommData.size());
    inputDesc.sizeInBytes = inputDesc.initialDataSize;
    inputDesc.name = L"Scene OMM Data";
    m_OmmData = CreateBuffer(cmd.Get(), inputDesc);

    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();
    Vector<D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO> ommInfos(primitives.size());
    u32 maxScratchSize = 0;
    u64 resultsSize = 0;
    for (u32 primIndex = 0; primIndex < primitives.size(); ++primIndex)
    {
        Primitive& prim = primitives[primIndex];
        const LoadedPrimitive& srcPrim = loadedPrimitives[primIndex];
        if (prim.alphaMode == static_cast<u32>(AlphaMode_Opaque) || srcPrim.ommDescCount == 0u)
        {
            continue;
        }

        const Vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> histogram = BuildOpacityMicromapHistogram(srcPrim);
        D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC arrayDesc{};
        arrayDesc.NumOmmHistogramEntries = static_cast<UINT>(histogram.size());
        arrayDesc.pOmmHistogram = histogram.data();
        arrayDesc.InputBuffer = m_OmmData->resource->GetGPUVirtualAddress() + prim.ommDataByteOffset;
        arrayDesc.PerOmmDescs.StartAddress = m_OmmDescs->resource->GetGPUVirtualAddress() + prim.ommDescByteOffset;
        arrayDesc.PerOmmDescs.StrideInBytes = sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC);

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
        inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY;
        inputs.NumDescs = 1u;
        inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        inputs.pOpacityMicromapArrayDesc = &arrayDesc;

        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO& info = ommInfos[primIndex];
        device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
        IE_Assert(info.ScratchDataSizeInBytes <= UINT32_MAX);
        maxScratchSize = IE_Max(maxScratchSize, static_cast<u32>(info.ScratchDataSizeInBytes));
        prim.ommArrayByteOffset = AlignOpacityMicromapOffset(resultsSize);
        resultsSize = prim.ommArrayByteOffset + info.ResultDataMaxSizeInBytes;
    }

    IE_Assert(resultsSize <= UINT32_MAX);
    BufferCreateDesc buildDesc{};
    buildDesc.heapType = D3D12_HEAP_TYPE_DEFAULT;
    buildDesc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    buildDesc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    buildDesc.finalState = buildDesc.initialState;
    buildDesc.sizeInBytes = maxScratchSize;
    buildDesc.name = L"Shared OMM Scratch";
    m_OmmScratch = CreateBuffer(cmd.Get(), buildDesc);

    buildDesc.initialState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    buildDesc.finalState = buildDesc.initialState;
    buildDesc.sizeInBytes = static_cast<u32>(resultsSize);
    buildDesc.name = L"Scene OMM Results";
    m_OmmResults = CreateBuffer(nullptr, buildDesc);

    for (u32 primIndex = 0; primIndex < primitives.size(); ++primIndex)
    {
        const Primitive& prim = primitives[primIndex];
        const LoadedPrimitive& srcPrim = loadedPrimitives[primIndex];
        if (prim.alphaMode == static_cast<u32>(AlphaMode_Opaque) || srcPrim.ommDescCount == 0u)
        {
            continue;
        }

        const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO& info = ommInfos[primIndex];
        IE_Assert(prim.ommArrayByteOffset + info.ResultDataMaxSizeInBytes <= resultsSize);
        const Vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> histogram = BuildOpacityMicromapHistogram(srcPrim);
        D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC arrayDesc{};
        arrayDesc.NumOmmHistogramEntries = static_cast<UINT>(histogram.size());
        arrayDesc.pOmmHistogram = histogram.data();
        arrayDesc.InputBuffer = m_OmmData->resource->GetGPUVirtualAddress() + prim.ommDataByteOffset;
        arrayDesc.PerOmmDescs.StartAddress = m_OmmDescs->resource->GetGPUVirtualAddress() + prim.ommDescByteOffset;
        arrayDesc.PerOmmDescs.StrideInBytes = sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC);

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
        build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY;
        build.Inputs.NumDescs = 1u;
        build.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        build.Inputs.pOpacityMicromapArrayDesc = &arrayDesc;
        build.DestAccelerationStructureData = m_OmmResults->resource->GetGPUVirtualAddress() + prim.ommArrayByteOffset;
        build.ScratchAccelerationStructureData = m_OmmScratch->resource->GetGPUVirtualAddress();
        cmd->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
        m_OmmScratch->UavBarrier(cmd);
    }

    const D3D12_RESOURCE_BARRIER resultBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_OmmResults->resource.Get());
    cmd->ResourceBarrier(1, &resultBarrier);
}

void Raytracing::FillOpacityMicromapLinkage(const Primitive& prim, D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC& ommLinkage) const
{
    ommLinkage = {};
    IE_Assert(m_OmmIndices != nullptr);
    ommLinkage.OpacityMicromapIndexBuffer.StartAddress = m_OmmIndices->resource->GetGPUVirtualAddress() + prim.ommIndexByteOffset;
    ommLinkage.OpacityMicromapIndexBuffer.StrideInBytes = sizeof(i32);
    ommLinkage.OpacityMicromapIndexFormat = DXGI_FORMAT_R32_UINT;
    ommLinkage.OpacityMicromapBaseLocation = 0u;
    ommLinkage.OpacityMicromapArray = prim.ommArrayByteOffset != UINT64_MAX ? m_OmmResults->resource->GetGPUVirtualAddress() + prim.ommArrayByteOffset : 0ull;
}
