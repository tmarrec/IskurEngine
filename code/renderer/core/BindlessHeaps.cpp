// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/BindlessHeaps.h"

namespace
{
u32 AllocateDescriptorIndex(Array<u32, BindlessHeapType_Count>& nextIndex, Array<Vector<u32>, BindlessHeapType_Count>& freeIndices, const BindlessHeapType heapType, const u32 capacity)
{
    if (!freeIndices[heapType].empty())
    {
        const u32 index = freeIndices[heapType].back();
        freeIndices[heapType].pop_back();
        return index;
    }

    IE_Assert(nextIndex[heapType] < capacity);
    return nextIndex[heapType]++;
}

void FreeDescriptorIndex(Array<Vector<u32>, BindlessHeapType_Count>& freeIndices, const BindlessHeapType heapType, const u32 index)
{
    if (index == UINT32_MAX)
    {
        return;
    }

    freeIndices[heapType].push_back(index);
}
} // namespace

void BindlessHeaps::Init(const ComPtr<ID3D12Device14>& device)
{
    m_Device = device;
    m_HandleSize[BindlessHeapType_CbvSrvUav] = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    m_HandleSize[BindlessHeapType_Sampler] = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);

    const auto createHeap = [&](BindlessHeapType heapType, const D3D12_DESCRIPTOR_HEAP_DESC& desc, const wchar_t* name) {
        IE_Check(m_Device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&m_Heaps[heapType])));
        IE_Check(m_Heaps[heapType]->SetName(name));
        m_Capacity[heapType] = desc.NumDescriptors;
        m_DescriptorHeaps[heapType] = m_Heaps[heapType].Get();
    };

    D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc{};
    descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    descriptorHeapDesc.NumDescriptors = 65536;
    descriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    createHeap(BindlessHeapType_CbvSrvUav, descriptorHeapDesc, L"CBV/SRV/UAV Heap");

    D3D12_DESCRIPTOR_HEAP_DESC samplerDescriptorHeapDesc{};
    samplerDescriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    samplerDescriptorHeapDesc.NumDescriptors = 4080;
    samplerDescriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    createHeap(BindlessHeapType_Sampler, samplerDescriptorHeapDesc, L"Sampler Heap");
}

u32 BindlessHeaps::CreateSRV(const ComPtr<ID3D12Resource>& resource, const D3D12_SHADER_RESOURCE_VIEW_DESC& srvDesc)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_Heaps[BindlessHeapType_CbvSrvUav]->GetCPUDescriptorHandleForHeapStart();
    const u32 index = AllocateDescriptorIndex(m_NextIndex, m_FreeIndices, BindlessHeapType_CbvSrvUav, m_Capacity[BindlessHeapType_CbvSrvUav]);
    handle.ptr += static_cast<size_t>(index) * m_HandleSize[BindlessHeapType_CbvSrvUav];
    m_Device->CreateShaderResourceView(resource.Get(), &srvDesc, handle);
    return index;
}

u32 BindlessHeaps::CreateUAV(const ComPtr<ID3D12Resource>& resource, const D3D12_UNORDERED_ACCESS_VIEW_DESC& uavDesc)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_Heaps[BindlessHeapType_CbvSrvUav]->GetCPUDescriptorHandleForHeapStart();
    const u32 index = AllocateDescriptorIndex(m_NextIndex, m_FreeIndices, BindlessHeapType_CbvSrvUav, m_Capacity[BindlessHeapType_CbvSrvUav]);
    handle.ptr += static_cast<size_t>(index) * m_HandleSize[BindlessHeapType_CbvSrvUav];
    m_Device->CreateUnorderedAccessView(resource.Get(), nullptr, &uavDesc, handle);
    return index;
}

u32 BindlessHeaps::CreateSampler(const D3D12_SAMPLER_DESC& samplerDesc)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_Heaps[BindlessHeapType_Sampler]->GetCPUDescriptorHandleForHeapStart();
    const u32 index = AllocateDescriptorIndex(m_NextIndex, m_FreeIndices, BindlessHeapType_Sampler, m_Capacity[BindlessHeapType_Sampler]);
    handle.ptr += static_cast<size_t>(index) * m_HandleSize[BindlessHeapType_Sampler];
    m_Device->CreateSampler(&samplerDesc, handle);
    return index;
}

void BindlessHeaps::FreeCbvSrvUav(u32& index)
{
    FreeDescriptorIndex(m_FreeIndices, BindlessHeapType_CbvSrvUav, index);
    index = UINT32_MAX;
}

void BindlessHeaps::ResetAll()
{
    m_NextIndex.fill(0);
    for (Vector<u32>& freeIndices : m_FreeIndices)
    {
        freeIndices.clear();
    }
}

const Array<ID3D12DescriptorHeap*, BindlessHeapType_Count>& BindlessHeaps::GetDescriptorHeaps() const
{
    return m_DescriptorHeaps;
}
