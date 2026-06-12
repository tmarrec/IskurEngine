// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <dxgi1_6.h>

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/DLSS.h"
#include "renderer/core/GpuResource.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/Shader.h"
#include "renderer/core/Texture.h"
#include "renderer/core/Timings.h"
#include "renderer/environment/Environments.h"
#include "renderer/passes/AutoExposure.h"
#include "renderer/passes/Bloom.h"
#include "renderer/passes/DLSSRRGuidePass.h"
#include "renderer/passes/DepthPrePass.h"
#include "renderer/passes/FrameGenerationPass.h"
#include "renderer/passes/GBufferPass.h"
#include "renderer/passes/PathTracePass.h"
#include "renderer/passes/ProceduralSkyPass.h"
#include "renderer/passes/SkyMotionPass.h"
#include "renderer/passes/ToneMap.h"
#include "renderer/passes/UiPass.h"
#include "renderer/passes/UpscalePass.h"
#include "renderer/scene/MeshFrameConstants.h"
#include "renderer/scene/Raytracing.h"
#include "renderer/scene/RenderSceneTypes.h"
#include "renderer/scene/SceneFrameUpdate.h"
#include "renderer/scene/SceneLibrary.h"
#include "renderer/scene/SceneResources.h"
#include "renderer/view/Camera.h"

class Window;

class Renderer
{
  public:
    explicit Renderer(Window& window);

    void Init();
    void Terminate();

    void Render();

    Camera& GetCamera();
    u32 GetStreamlineFrameIndex() const;

    void RequestShaderReload();
    void RequestSceneSwitch(const String& sceneFile);
    void RequestDLSSMode(DLSS::Mode mode);
    void RequestFrameGenerationEnabled(bool enabled);

  private:
    Window& m_Window;

    void InvalidateRuntimeDescriptorIndices();
    void PrepareRuntimeReload();
    void RecreateRuntimeFrameResources(bool recreateSkyCube);

    // Keep the device layer declared before allocator-backed resources so it outlives them.
    RenderDevice m_RenderDevice;
    BindlessHeaps m_BindlessHeaps;
    SceneLibrary m_SceneLibrary;
    SceneResources m_SceneResources;

    DepthPrePass m_DepthPrePass;
    GBufferPass m_GBufferPass;
    PathTracePass m_PathTracePass;
    UpscalePass m_UpscalePass;
    FrameGenerationPass m_FrameGenerationPass;
    UiPass m_UiPass;
    MeshFrameConstants m_MeshFrameConstants;
    SharedPtr<Shader> m_MeshAmplificationShader;

    struct FrameResolution
    {
        XMUINT2 renderSize{};
        XMUINT2 presentSize{};
    } m_FrameResolution{};

    void SetRenderAndPresentSize();

    void ReloadRuntimeAndScene(const String& sceneFile);
    void ReloadRuntimeForUpscalingConfigChange();
    void LoadScene(const String& sceneFile);
    void ProcessPendingRuntimeChanges();
    void BeginFrame(RenderDevice::PerFrameData& frameData, ComPtr<ID3D12GraphicsCommandList7>& cmd, Camera::FrameData& cameraFrameData);
    void Pass_PathTrace(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Camera::FrameData& cameraFrameData);
    void Pass_ImGui(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Camera::FrameData& cameraFrameData);
    void EndFrame(const RenderDevice::PerFrameData& frameData, const ComPtr<ID3D12GraphicsCommandList7>& cmd);

    void WaitForGpuIdle();
    void ReloadShaders();

    u32 m_FrameInFlightIdx = 0;
    u32 m_FrameIndex = 0;
    u32 m_StreamlineFrameIndex = 0;

    D3D12_VIEWPORT m_RenderViewport = {0, 0, 0, 0, 0, 0};
    D3D12_RECT m_RenderRect = {0, 0, 0, 0};
    D3D12_VIEWPORT m_PresentViewport = {0, 0, 0, 0, 0, 0};
    D3D12_RECT m_PresentRect = {0, 0, 0, 0};

    TimingState m_GpuTimingState{};
    CpuTimers m_CpuTimers{};
    TimingState m_CpuTimingState{};
    TimingState m_FrameTimingState{};

    Camera m_Camera;
    Raytracing m_Raytracing;
    SceneFrameUpdate m_SceneFrameUpdate;
    AutoExposure m_AutoExposure;
    ProceduralSkyPass m_ProceduralSkyPass;
    SkyMotionPass m_SkyMotionPass;
    DLSSRRGuidePass m_DLSSRRGuidePass;
    Bloom m_Bloom;
    ToneMap m_ToneMap;
    DLSS::Mode m_DLSSMode = DLSS::Mode::Quality;
    DLSS::Mode m_PendingDLSSMode = DLSS::Mode::Quality;
    bool m_FrameGenerationEnabled = true;
    bool m_PendingFrameGenerationEnabled = true;
    String m_RequestedSceneFile;

    Environments m_Environments;

    bool m_PendingShaderReload = false;
    bool m_SceneGpuWorkPending = false;
    ComPtr<ID3D12CommandAllocator> m_SceneUploadCommandAllocator;
    ComPtr<ID3D12GraphicsCommandList7> m_SceneUploadCommandList;
};
