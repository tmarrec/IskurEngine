// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

namespace DLSS
{
struct FrameGenerationOptionsDesc
{
    bool enabled = false;
    u32 renderWidth = 0;
    u32 renderHeight = 0;
    u32 outputWidth = 0;
    u32 outputHeight = 0;
    DXGI_FORMAT backBufferFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT motionVectorsFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT hudlessFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT uiFormat = DXGI_FORMAT_UNKNOWN;
};

struct FrameGenerationTagDesc
{
    ID3D12GraphicsCommandList* cmd = nullptr;
    u32 streamlineFrameIndex = 0;
    bool valid = false;

    ID3D12Resource* depth = nullptr;
    ID3D12Resource* motionVectors = nullptr;
    ID3D12Resource* hudlessColor = nullptr;
    ID3D12Resource* uiColorAndAlpha = nullptr;

    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT motionVectorsFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT hudlessFormat = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT uiFormat = DXGI_FORMAT_UNKNOWN;

    D3D12_RESOURCE_STATES depthState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES motionVectorsState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES hudlessState = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES uiState = D3D12_RESOURCE_STATE_COMMON;

    u32 renderWidth = 0;
    u32 renderHeight = 0;
    u32 outputWidth = 0;
    u32 outputHeight = 0;
};

struct FrameGenerationState
{
    u32 status = 0;
    u32 numFramesActuallyPresented = 0;
};

void SetFrameGenerationFeatureLoaded(bool loaded);
void SetFrameGenerationOptions(const FrameGenerationOptionsDesc& desc);
void TagFrameGenerationInputs(const FrameGenerationTagDesc& desc);
void GetFrameGenerationState(FrameGenerationState& outState);
} // namespace DLSS
