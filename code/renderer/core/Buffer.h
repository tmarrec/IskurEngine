// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/GpuResource.h"

struct Buffer : public GpuResource
{
    ComPtr<D3D12MA::Allocation> allocation;
    u32 srvIndex = UINT32_MAX;
    u32 uavIndex = UINT32_MAX;
    u32 numElements = 0;

    void InvalidateDescriptors()
    {
        srvIndex = UINT32_MAX;
        uavIndex = UINT32_MAX;
    }
};

struct BufferCreateDesc
{
    enum class ViewKind : u8
    {
        None,
        Structured,
        Raw,
    };

    // Resource
    u32 sizeInBytes = 0;
    D3D12_HEAP_TYPE heapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_FLAGS resourceFlags = D3D12_RESOURCE_FLAG_NONE;

    // Views
    ViewKind viewKind = ViewKind::None;
    bool createSRV = false;
    bool createUAV = false;

    // Structured view params
    u32 strideInBytes = 0;

    // Optional init data (copied at creation)
    const void* initialData = nullptr;
    u32 initialDataSize = 0;

    // States
    // - initialState: used when there is NO initialData (and cmd is provided) to transition after creation
    // - finalState: used when there IS initialData (after copy) to transition to final
    D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES finalState = D3D12_RESOURCE_STATE_COMMON;

    // Debug
    std::wstring name = L"Buffer";

    template <typename... Args> void SetNamef(const wchar_t* format, Args... args)
    {
        name = FormatGpuResourceName(format, args...);
    }
};
