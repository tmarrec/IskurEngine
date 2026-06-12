// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "renderer/view/Camera.h"

namespace DLSS
{
struct CommonConstantsDesc
{
    u32 streamlineFrameIndex = 0;

    XMFLOAT4X4 projectionNoJitter;
    XMFLOAT4X4 prevProjectionNoJitter;
    XMFLOAT4X4 invView;
    XMFLOAT4X4 prevView;
    XMFLOAT3 cameraPos;

    f32 cameraFov = 0.0f;
    f32 cameraAspect = 0.0f;
    f32 cameraNear = 0.0f;
    f32 cameraFar = 0.0f;
    f32 jitterOffsetX = 0.0f;
    f32 jitterOffsetY = 0.0f;
    bool reset = false;
};

struct CommonConstantsInput
{
    const Camera::FrameData& cameraFrameData;
    u32 streamlineFrameIndex = 0;
    f32 cameraFov = 0.0f;
    f32 cameraAspect = 0.0f;
    f32 jitterOffsetX = 0.0f;
    f32 jitterOffsetY = 0.0f;
    bool reset = false;
};

void SubmitCommonConstants(const CommonConstantsInput& input);
void SetCommonConstants(const CommonConstantsDesc& desc);
} // namespace DLSS
