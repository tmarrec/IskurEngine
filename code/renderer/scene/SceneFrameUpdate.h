// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <d3d12.h>

#include "common/Types.h"

#include "renderer/scene/Culling.h"
#include "renderer/scene/DebugInstanceMotion.h"
#include "renderer/view/Camera.h"

class Raytracing;
class SceneResources;
struct CpuTimers;

class SceneFrameUpdate
{
  public:
    struct UpdateInput
    {
        SceneResources& sceneResources;
        Raytracing& raytracing;
        const Camera::FrameData& cameraFrameData;
        const ComPtr<ID3D12GraphicsCommandList7>& cmd;
        f32 deltaTimeSeconds = 0.0f;
        f32 aspectRatio = 0.0f;
        CpuTimers& cpuTimers;
    };

    void Reset();
    void Update(const UpdateInput& input);

    const PrimitiveBuckets& GetPrimitiveBuckets() const;

  private:
    Culling m_Culling;
    DebugInstanceMotion m_DebugInstanceMotion;
};
