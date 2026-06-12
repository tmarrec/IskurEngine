// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Texture.h"

struct GBuffer
{
    static constexpr u32 targetCount = 7;
    static constexpr Array<DXGI_FORMAT, targetCount> targetFormats = {
        DXGI_FORMAT_R8G8B8A8_UNORM,     // Albedo
        DXGI_FORMAT_R16G16B16A16_FLOAT, // Normal + Roughness
        DXGI_FORMAT_R16G16_SNORM,       // NormalGeo
        DXGI_FORMAT_R16_UNORM,          // Metallic
        DXGI_FORMAT_R16G16_FLOAT,       // Motion vector
        DXGI_FORMAT_R8_UNORM,           // AO
        DXGI_FORMAT_R11G11B10_FLOAT,    // Emissive
    };
    static constexpr Array<const wchar_t*, targetCount> targetNames = {
        L"GBuffer Albedo", L"GBuffer Normal Roughness", L"GBuffer Normal Geometry", L"GBuffer Metallic", L"GBuffer Motion Vector", L"GBuffer AO", L"GBuffer Emissive",
    };

    RenderTarget albedo;
    RenderTarget normal;
    RenderTarget normalGeo;
    RenderTarget material;
    RenderTarget motionVector;
    RenderTarget ao;
    RenderTarget emissive;

    ComPtr<ID3D12DescriptorHeap> rtvHeap;

    Array<RenderTarget*, targetCount> GetTargets()
    {
        return {&albedo, &normal, &normalGeo, &material, &motionVector, &ao, &emissive};
    }

    Array<D3D12_CPU_DESCRIPTOR_HANDLE, targetCount> GetRtvs() const
    {
        return {albedo.rtv, normal.rtv, normalGeo.rtv, material.rtv, motionVector.rtv, ao.rtv, emissive.rtv};
    }

    void InvalidateSrvIndices()
    {
        for (RenderTarget* target : GetTargets())
        {
            target->InvalidateSrv();
        }
    }
};
