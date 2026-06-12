// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/DLSS.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/passes/GBuffer.h"
#include "renderer/ui/ImGui.h"
#include "renderer/view/Camera.h"

class Environments;
class Renderer;
class SceneLibrary;
class SceneResources;
class Window;

class UiPass
{
  public:
    struct CommonInput
    {
        Renderer& renderer;
        Window& window;
        SceneLibrary& sceneLibrary;
        SceneResources& sceneResources;
        Environments& environments;
        const Camera::FrameData& cameraFrameData;
        DLSS::Mode dlssMode = DLSS::Mode::Quality;
        bool frameGenerationEnabled = false;
        u32 frameGenerationPresentedFrames = 1;
    };

    struct PassInput
    {
        CommonInput common;
        RenderTarget& target;
        D3D12_VIEWPORT viewport{};
        D3D12_RECT rect{};
        const TimingState& gpuTimingState;
        const TimingState& cpuTimingState;
        f32 timingWindowMs = 0.0f;
        const GBuffer& gbuffer;
        const DepthTexture& depth;
        const Texture& pathTraceOutput;
        const Texture& pathTraceHitDistance;
        const Texture& dlssRRDiffuseAlbedoGuide;
        const Texture& dlssRRSpecularAlbedoGuide;
        const Texture& dlssRROutput;
        f64 frameTimeMs = 0.0;
    };

    void Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PassInput& input);

  private:
    static ImGui_FrameStats BuildFrameStats(const Camera::FrameData& cameraFrameData, f64 frameTimeMs);

    Array<ImGui_TimingValue, TimingState::kMaxTimings> m_GpuTimings{};
    Array<ImGui_TimingValue, TimingState::kMaxTimings> m_CpuTimings{};
};
