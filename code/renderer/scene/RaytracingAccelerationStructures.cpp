// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/Raytracing.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/RuntimeState.h"
#include "renderer/scene/SceneLoader.h"

namespace
{
u64 AlignAccelerationStructureOffset(u64 value)
{
    constexpr u64 alignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    return (value + alignment - 1u) / alignment * alignment;
}

void FillInstanceTransform(D3D12_RAYTRACING_INSTANCE_DESC& dst, const XMFLOAT4X4& m)
{
    dst.Transform[0][0] = m._11;
    dst.Transform[0][1] = m._21;
    dst.Transform[0][2] = m._31;
    dst.Transform[0][3] = m._41;

    dst.Transform[1][0] = m._12;
    dst.Transform[1][1] = m._22;
    dst.Transform[1][2] = m._32;
    dst.Transform[1][3] = m._42;

    dst.Transform[2][0] = m._13;
    dst.Transform[2][1] = m._23;
    dst.Transform[2][2] = m._33;
    dst.Transform[2][3] = m._43;
}

Vector<D3D12_RAYTRACING_INSTANCE_DESC> BuildRaytracingInstanceDescs(const Vector<Primitive>& primitives, const Vector<RTInstance>& instances, const bool blasUsesOpacityMicromaps)
{
    Vector<D3D12_RAYTRACING_INSTANCE_DESC> instanceDescs;
    instanceDescs.reserve(instances.size());
    for (const RTInstance& inst : instances)
    {
        IE_Assert(inst.primIndex < primitives.size());
        const Primitive& prim = primitives[inst.primIndex];

        D3D12_RAYTRACING_INSTANCE_DESC desc;
        desc.InstanceMask = 0xFF;
        desc.Flags = (blasUsesOpacityMicromaps && !g_Settings.rtOmmsEnabled) ? D3D12_RAYTRACING_INSTANCE_FLAG_DISABLE_OMMS : D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
        desc.AccelerationStructure = prim.blas->resource->GetGPUVirtualAddress() + prim.blasByteOffset;
        desc.InstanceID = inst.primIndex;
        desc.InstanceContributionToHitGroupIndex = 0u;
        FillInstanceTransform(desc, inst.world);

        instanceDescs.push_back(desc);
    }
    return instanceDescs;
}
} // namespace

void Raytracing::CreateBottomLevelAccelerationStructures(const ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives,
                                                         Vector<RTPrimInfo>& primInfos)
{
    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
    in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    m_BlasUsesOpacityMicromaps = g_Settings.rtOmmsEnabled;
    if (m_BlasUsesOpacityMicromaps)
    {
        in.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_DISABLE_OMMS;
    }
    in.NumDescs = 1;
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;

    if (m_BlasUsesOpacityMicromaps)
    {
        CreateOpacityMicromapResources(cmd, primitives, loadedPrimitives);
    }

    BufferCreateDesc scratchDesc{};
    scratchDesc.heapType = D3D12_HEAP_TYPE_DEFAULT;
    scratchDesc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    scratchDesc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    scratchDesc.finalState = scratchDesc.initialState;

    u32 maxBlasScratchSize = 0;
    u64 blasResultsSize = 0;
    Vector<D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO> blasInfos(primitives.size());
    for (u32 primIndex = 0; primIndex < primitives.size(); ++primIndex)
    {
        Primitive& prim = primitives[primIndex];
        const LoadedPrimitive& srcPrim = loadedPrimitives[primIndex];
        const u32 indexCount = srcPrim.indexCount;
        const u32 vertexCount = srcPrim.vertexCount;
        IE_Assert(prim.alphaMode < static_cast<u32>(AlphaMode_Count));
        const bool alphaTested = prim.alphaMode != static_cast<u32>(AlphaMode_Opaque);

        IE_Assert(prim.vertices && prim.vertices->resource);
        IE_Assert(prim.rtIndices && prim.rtIndices->resource);

        D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC trianglesDesc{};
        trianglesDesc.Transform3x4 = 0;
        trianglesDesc.IndexFormat = DXGI_FORMAT_R32_UINT;
        trianglesDesc.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        trianglesDesc.IndexCount = indexCount;
        trianglesDesc.VertexCount = vertexCount;
        trianglesDesc.IndexBuffer = prim.rtIndices->resource->GetGPUVirtualAddress() + prim.indexByteOffset;
        trianglesDesc.VertexBuffer.StartAddress = prim.vertices->resource->GetGPUVirtualAddress() + prim.vertexByteOffset;
        trianglesDesc.VertexBuffer.StrideInBytes = sizeof(Vertex);

        D3D12_RAYTRACING_GEOMETRY_DESC geom{};
        geom.Flags = alphaTested ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC ommLinkage{};

        if (alphaTested && m_BlasUsesOpacityMicromaps)
        {
            FillOpacityMicromapLinkage(prim, ommLinkage);
            geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES;
            geom.OmmTriangles.pTriangles = &trianglesDesc;
            geom.OmmTriangles.pOmmLinkage = &ommLinkage;
        }
        else
        {
            geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geom.Triangles = trianglesDesc;
        }

        in.pGeometryDescs = &geom;

        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO& info = blasInfos[primIndex];
        device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
        IE_Assert(info.ScratchDataSizeInBytes <= UINT32_MAX);
        IE_Assert(info.ResultDataMaxSizeInBytes <= UINT32_MAX);
        maxBlasScratchSize = IE_Max(maxBlasScratchSize, static_cast<u32>(info.ScratchDataSizeInBytes));
        prim.blasByteOffset = AlignAccelerationStructureOffset(blasResultsSize);
        blasResultsSize = prim.blasByteOffset + info.ResultDataMaxSizeInBytes;
    }

    IE_Assert(blasResultsSize <= UINT32_MAX);

    scratchDesc.sizeInBytes = maxBlasScratchSize;
    scratchDesc.name = L"Shared BLAS Scratch";
    m_BlasScratch = CreateBuffer(cmd.Get(), scratchDesc);

    BufferCreateDesc resultDesc{};
    resultDesc.sizeInBytes = static_cast<u32>(blasResultsSize);
    resultDesc.heapType = D3D12_HEAP_TYPE_DEFAULT;
    resultDesc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    resultDesc.initialState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    resultDesc.finalState = resultDesc.initialState;
    resultDesc.name = L"Scene BLAS Results";
    m_BlasResults = CreateBuffer(nullptr, resultDesc);

    for (u32 primIndex = 0; primIndex < primitives.size(); ++primIndex)
    {
        Primitive& prim = primitives[primIndex];
        const LoadedPrimitive& srcPrim = loadedPrimitives[primIndex];
        const bool alphaTested = prim.alphaMode != static_cast<u32>(AlphaMode_Opaque);

        primInfos[primIndex].vbSrvIndex = prim.vertices->srvIndex;
        primInfos[primIndex].ibSrvIndex = prim.rtIndices->srvIndex;
        primInfos[primIndex].materialIdx = prim.materialIndex;

        D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC trianglesDesc{};
        trianglesDesc.IndexFormat = DXGI_FORMAT_R32_UINT;
        trianglesDesc.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        trianglesDesc.IndexCount = srcPrim.indexCount;
        trianglesDesc.VertexCount = srcPrim.vertexCount;
        trianglesDesc.IndexBuffer = prim.rtIndices->resource->GetGPUVirtualAddress() + prim.indexByteOffset;
        trianglesDesc.VertexBuffer.StartAddress = prim.vertices->resource->GetGPUVirtualAddress() + prim.vertexByteOffset;
        trianglesDesc.VertexBuffer.StrideInBytes = sizeof(Vertex);

        D3D12_RAYTRACING_GEOMETRY_DESC geom{};
        geom.Flags = alphaTested ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC ommLinkage{};
        if (alphaTested && m_BlasUsesOpacityMicromaps)
        {
            FillOpacityMicromapLinkage(prim, ommLinkage);
            geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES;
            geom.OmmTriangles.pTriangles = &trianglesDesc;
            geom.OmmTriangles.pOmmLinkage = &ommLinkage;
        }
        else
        {
            geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geom.Triangles = trianglesDesc;
        }

        in.pGeometryDescs = &geom;
        const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO& info = blasInfos[primIndex];
        IE_Assert(prim.blasByteOffset + info.ResultDataMaxSizeInBytes <= blasResultsSize);
        prim.blas = m_BlasResults;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
        build.DestAccelerationStructureData = prim.blas->resource->GetGPUVirtualAddress() + prim.blasByteOffset;
        build.Inputs = in;
        build.SourceAccelerationStructureData = 0;
        build.ScratchAccelerationStructureData = m_BlasScratch->resource->GetGPUVirtualAddress();

        cmd->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
        m_BlasScratch->UavBarrier(cmd);
    }
}

void Raytracing::CreateRTPrimInfoBuffer(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<RTPrimInfo>& primInfos)
{
    BufferCreateDesc d{};
    d.sizeInBytes = static_cast<u32>(primInfos.size() * sizeof(RTPrimInfo));
    d.strideInBytes = sizeof(RTPrimInfo);
    d.heapType = D3D12_HEAP_TYPE_DEFAULT;
    d.viewKind = BufferCreateDesc::ViewKind::Structured;
    d.createSRV = true;
    d.createUAV = false;
    d.initialState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.finalState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.name = L"RT Primitive Info Buffer";

    m_RTPrimInfoBuffer = CreateBuffer(nullptr, d);
    m_RenderDevice.SetBufferData(cmd, m_RTPrimInfoBuffer, primInfos.data(), d.sizeInBytes, 0);
}

void Raytracing::CreateTopLevelAccelerationStructure(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<Primitive>& primitives, const Vector<RTInstance>& instances)
{
    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();

    const Vector<D3D12_RAYTRACING_INSTANCE_DESC> instanceDescs = BuildRaytracingInstanceDescs(primitives, instances, m_BlasUsesOpacityMicromaps);
    CreateInstanceDescBuffer(instanceDescs);

    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS topLevelInputs = CreateTopLevelInputs(
        static_cast<u32>(instanceDescs.size()), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE);

    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO topInfo;
    device->GetRaytracingAccelerationStructurePrebuildInfo(&topLevelInputs, &topInfo);

    BufferCreateDesc d{};
    d.heapType = D3D12_HEAP_TYPE_DEFAULT;
    d.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    d.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    d.finalState = d.initialState;
    d.sizeInBytes = static_cast<u32>(topInfo.ScratchDataSizeInBytes);
    d.name = L"RT TLAS Scratch";
    m_TlasScratch = CreateBuffer(cmd.Get(), d);

    d.sizeInBytes = static_cast<u32>(topInfo.ResultDataMaxSizeInBytes);
    d.name = L"RT TLAS";
    d.initialState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    d.finalState = d.initialState;
    m_Tlas = CreateBuffer(nullptr, d);

    BuildTopLevelAccelerationStructure(cmd, topLevelInputs);

    D3D12_SHADER_RESOURCE_VIEW_DESC tlasSrvDesc;
    tlasSrvDesc.Format = DXGI_FORMAT_UNKNOWN;
    tlasSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
    tlasSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    tlasSrvDesc.RaytracingAccelerationStructure.Location = m_Tlas->resource->GetGPUVirtualAddress();
    m_TlasSrvIndex = m_BindlessHeaps.CreateSRV(nullptr, tlasSrvDesc);
}

void Raytracing::CreateInstanceDescBuffer(const Vector<D3D12_RAYTRACING_INSTANCE_DESC>& instanceDescs)
{
    BufferCreateDesc d{};
    d.sizeInBytes = static_cast<u32>(instanceDescs.size() * sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
    d.strideInBytes = 0;
    d.heapType = D3D12_HEAP_TYPE_UPLOAD;
    d.viewKind = BufferCreateDesc::ViewKind::None;
    d.createSRV = false;
    d.createUAV = false;
    d.initialState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.finalState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.SetNamef(L"RT Instance Descs (%u)", static_cast<u32>(instanceDescs.size()));
    m_InstanceDescs = CreateBuffer(nullptr, d);

    UploadInstanceDescs(instanceDescs);
}

void Raytracing::UploadInstanceDescs(const Vector<D3D12_RAYTRACING_INSTANCE_DESC>& instanceDescs)
{
    IE_Assert(m_InstanceDescs && m_InstanceDescs->resource);

    const u64 instanceDescBytes = static_cast<u64>(instanceDescs.size()) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC);
    IE_Assert(m_InstanceDescs->resource->GetDesc().Width == instanceDescBytes);

    u8* mapped = nullptr;
    IE_Check(m_InstanceDescs->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
    std::memcpy(mapped, instanceDescs.data(), instanceDescBytes);
    m_InstanceDescs->Unmap(0, nullptr);
}

D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS Raytracing::CreateTopLevelInputs(u32 instanceCount, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags) const
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS topLevelInputs;
    topLevelInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    topLevelInputs.Flags = flags;
    topLevelInputs.NumDescs = instanceCount;
    topLevelInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    topLevelInputs.InstanceDescs = m_InstanceDescs->resource->GetGPUVirtualAddress();
    return topLevelInputs;
}

void Raytracing::BuildTopLevelAccelerationStructure(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& topLevelInputs,
                                                    D3D12_GPU_VIRTUAL_ADDRESS sourceAccelerationStructure) const
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC topBuild;
    topBuild.Inputs = topLevelInputs;
    topBuild.ScratchAccelerationStructureData = m_TlasScratch->resource->GetGPUVirtualAddress();
    topBuild.DestAccelerationStructureData = m_Tlas->resource->GetGPUVirtualAddress();
    topBuild.SourceAccelerationStructureData = sourceAccelerationStructure;

    cmd->BuildRaytracingAccelerationStructure(&topBuild, 0, nullptr);

    const D3D12_RESOURCE_BARRIER tlasBarrier = CD3DX12_RESOURCE_BARRIER::UAV(m_Tlas->resource.Get());
    cmd->ResourceBarrier(1, &tlasBarrier);
}

void Raytracing::UpdateInstances(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<Primitive>& primitives, const Vector<RTInstance>& instances)
{
    IE_Assert(m_InstanceDescs && m_InstanceDescs->resource && m_Tlas && m_Tlas->resource && m_TlasScratch && m_TlasScratch->resource);
    const Vector<D3D12_RAYTRACING_INSTANCE_DESC> instanceDescs = BuildRaytracingInstanceDescs(primitives, instances, m_BlasUsesOpacityMicromaps);

    UploadInstanceDescs(instanceDescs);

    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS topLevelInputs = CreateTopLevelInputs(
        static_cast<u32>(instanceDescs.size()), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE |
                                                    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE);
    BuildTopLevelAccelerationStructure(cmd, topLevelInputs, m_Tlas->resource->GetGPUVirtualAddress());
}
