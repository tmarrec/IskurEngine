// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/scene/Primitive.h"
#include "renderer/scene/RenderSceneTypes.h"

class BindlessHeaps;
class RenderDevice;
struct LoadedPrimitive;

class Raytracing
{
  public:
    Raytracing(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps);

    Raytracing(const Raytracing&) = delete;
    Raytracing& operator=(const Raytracing&) = delete;

    void Init(ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives, const Vector<RTInstance>& instances);
    void ReleaseBuildResources();

    void UpdateInstances(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<Primitive>& primitives, const Vector<RTInstance>& instances);

    u32 GetTlasSrvIndex() const;
    u32 GetRTPrimInfoBufferSrvIndex() const;

  private:
    SharedPtr<Buffer> CreateBuffer(ID3D12GraphicsCommandList7* cmd, const BufferCreateDesc& createDesc);
    void CreateBottomLevelAccelerationStructures(const ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives,
                                                 Vector<RTPrimInfo>& primInfos);
    void CreateOpacityMicromapResources(const ComPtr<ID3D12GraphicsCommandList7>& cmd, Vector<Primitive>& primitives, const Vector<LoadedPrimitive>& loadedPrimitives);
    void FillOpacityMicromapLinkage(const Primitive& prim, D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC& ommLinkage) const;
    void CreateRTPrimInfoBuffer(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<RTPrimInfo>& primInfos);
    void CreateTopLevelAccelerationStructure(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<Primitive>& primitives, const Vector<RTInstance>& instances);
    void CreateInstanceDescBuffer(const Vector<D3D12_RAYTRACING_INSTANCE_DESC>& instanceDescs);
    void UploadInstanceDescs(const Vector<D3D12_RAYTRACING_INSTANCE_DESC>& instanceDescs);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS CreateTopLevelInputs(u32 instanceCount, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags) const;
    void BuildTopLevelAccelerationStructure(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& topLevelInputs,
                                            D3D12_GPU_VIRTUAL_ADDRESS sourceAccelerationStructure = 0) const;

    RenderDevice& m_RenderDevice;
    BindlessHeaps& m_BindlessHeaps;

    SharedPtr<Buffer> m_RTPrimInfoBuffer;
    SharedPtr<Buffer> m_BlasResults;
    SharedPtr<Buffer> m_BlasScratch;
    SharedPtr<Buffer> m_OmmIndices;
    SharedPtr<Buffer> m_OmmDescs;
    SharedPtr<Buffer> m_OmmData;
    SharedPtr<Buffer> m_OmmResults;
    SharedPtr<Buffer> m_OmmScratch;
    SharedPtr<Buffer> m_TlasScratch;
    SharedPtr<Buffer> m_Tlas;
    SharedPtr<Buffer> m_InstanceDescs;

    u32 m_TlasSrvIndex = UINT_MAX;
    bool m_BlasUsesOpacityMicromaps = false;
};
