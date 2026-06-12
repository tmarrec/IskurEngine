// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

namespace DLSS
{
enum class Mode : u8
{
    DLAA,
    Quality,
    Balanced,
    Performance,
    UltraPerformance
};

struct OptimalSettings
{
    u32 renderWidth = 0;
    u32 renderHeight = 0;
};

struct EvaluateDesc
{
    ID3D12GraphicsCommandList* cmd = nullptr;

    ID3D12Resource* colorIn = nullptr;
    ID3D12Resource* colorOut = nullptr;
    ID3D12Resource* depth = nullptr;
    ID3D12Resource* motionVectors = nullptr;
    ID3D12Resource* exposure = nullptr;
    ID3D12Resource* diffuseAlbedo = nullptr;
    ID3D12Resource* specularAlbedo = nullptr;
    ID3D12Resource* normalRoughness = nullptr;
    ID3D12Resource* specularHitDistance = nullptr;

    DXGI_FORMAT colorInFormat;
    DXGI_FORMAT colorOutFormat;
    DXGI_FORMAT depthFormat;
    DXGI_FORMAT motionVectorsFormat;
    DXGI_FORMAT exposureFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT diffuseAlbedoFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT specularAlbedoFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT normalRoughnessFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT specularHitDistanceFormat = DXGI_FORMAT_UNKNOWN;

    D3D12_RESOURCE_STATES colorInState;
    D3D12_RESOURCE_STATES colorOutState;
    D3D12_RESOURCE_STATES depthState;
    D3D12_RESOURCE_STATES motionVectorsState;
    D3D12_RESOURCE_STATES exposureState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES diffuseAlbedoState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES specularAlbedoState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES normalRoughnessState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES specularHitDistanceState = D3D12_RESOURCE_STATE_COMMON;

    u32 renderWidth = 0;
    u32 renderHeight = 0;
    u32 outputWidth = 0;
    u32 outputHeight = 0;
    u32 streamlineFrameIndex = 0;
    Mode mode = Mode::Quality;
    XMFLOAT4X4 invView;
};

void GetOptimalSettings(u32 outputWidth, u32 outputHeight, Mode mode, OptimalSettings& outSettings);
void Evaluate(const EvaluateDesc& desc);
void VerifyLoaded();
} // namespace DLSS
