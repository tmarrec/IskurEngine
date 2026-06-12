// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/GpuResource.h"

struct Texture : public GpuResource
{
    ComPtr<D3D12MA::Allocation> allocation;
    u32 srvIndex = UINT32_MAX;
    u32 uavIndex = UINT32_MAX;

    void InvalidateDescriptors()
    {
        srvIndex = UINT32_MAX;
        uavIndex = UINT32_MAX;
    }
};

struct RenderTarget : public GpuResource
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = {};
    u32 srvIndex = UINT32_MAX;

    void InvalidateSrv()
    {
        srvIndex = UINT32_MAX;
    }
};

struct DepthTexture : public GpuResource
{
    ComPtr<D3D12MA::Allocation> allocation;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = {};
    u32 srvIndex = UINT32_MAX;

    void InvalidateSrv()
    {
        srvIndex = UINT32_MAX;
    }
};

inline void ReleaseTextureDescriptors(BindlessHeaps& bindlessHeaps, Texture& texture)
{
    bindlessHeaps.FreeCbvSrvUav(texture.srvIndex);
    bindlessHeaps.FreeCbvSrvUav(texture.uavIndex);
}
