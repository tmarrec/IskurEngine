// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <d3d12.h>

#include "common/Types.h"
#include "renderer/view/Camera.h"

class BindlessHeaps;
class RenderDevice;
struct Buffer;

class MeshFrameConstants
{
  public:
    struct UploadInput
    {
        const Camera::FrameData& cameraFrameData;
        XMUINT2 renderSize{};
        XMUINT2 presentSize{};
        u32 frameInFlightIdx = 0;
        bool gpuFrustumCullingEnabled = false;
        bool gpuBackfaceCullingEnabled = false;
    };

    void Create(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps);
    void Terminate();
    void Upload(const UploadInput& input);

    D3D12_GPU_VIRTUAL_ADDRESS GetGpuAddress(u32 frameInFlightIdx) const;

  private:
    SharedPtr<Buffer> m_Buffer;
    u8* m_Mapped = nullptr;
    u32 m_Stride = 0;
};
