// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/Renderer.h"

#include "common/CommandLineArguments.h"
#include "renderer/core/DLSS.h"
#include "renderer/core/PipelineHelpers.h"
#include "renderer/core/Streamline.h"
#include "renderer/scene/Raytracing.h"
#include "renderer/scene/SceneLoader.h"
#include "renderer/ui/ImGui.h"
#include "renderer/view/Camera.h"
#include "renderer/view/TemporalJitter.h"
#include "window/Window.h"

#include <chrono>

Renderer::Renderer(Window& window)
    : m_Window(window), m_RenderDevice(), m_BindlessHeaps(), m_SceneResources(m_RenderDevice, m_BindlessHeaps), m_Camera(window), m_Raytracing(m_RenderDevice, m_BindlessHeaps)
{
}

void Renderer::Init()
{
    m_Camera.Init();

    const CommandLineArguments& args = GetCommandLineArguments();
    if (args.nsight)
    {
        g_Settings.rtOmmsEnabled = false;
        g_Settings.rtUse2StateOmmRays = false;
        IE_LogWarn("Nsight mode enabled: OMM disabled.");
    }

    m_FrameResolution.presentSize = m_Window.GetResolution();
    m_RenderDevice.Init(m_Window, m_FrameResolution.presentSize);
    if (args.nsight)
    {
        m_FrameGenerationEnabled = false;
        m_PendingFrameGenerationEnabled = false;
    }
    Streamline::InitPCLForCurrentThread(GetCurrentThreadId());
    Streamline::ApplyReflexOptions();
    Shader::VerifyRequiredShaderModelSupport(m_RenderDevice.GetDevice());
    SetRenderAndPresentSize();

    m_BindlessHeaps.Init(m_RenderDevice.GetDevice());

    m_ToneMap.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.presentSize);
    m_DepthPrePass.CreateResources(m_RenderDevice, m_FrameResolution.renderSize);
    m_MeshFrameConstants.Create(m_RenderDevice, m_BindlessHeaps);

    m_Environments.Load();
    m_RenderDevice.CreateGPUTimers(m_GpuTimingState);

    m_SceneLibrary.Refresh();
    const String startupSceneArg = args.sceneFile.empty() ? "Sponza" : args.sceneFile;
    String startupScene = m_SceneLibrary.ResolveSceneName(startupSceneArg);
    const Vector<String>& loadableScenes = m_SceneLibrary.GetLoadableScenes();
    if (loadableScenes.empty())
    {
        IE_LogError("No compatible scene packs were found in data/scenes. Repack scenes with a scene packer that produces .ikp version {}.", IEPack::PACK_VERSION_LATEST);
        IE_Assert(false);
    }
    else if (!m_SceneLibrary.CanLoadScene(startupScene))
    {
        const SceneUtils::SceneListEntry* startupSceneInfo = m_SceneLibrary.FindScene(startupSceneArg);
        if (startupSceneInfo != nullptr && startupSceneInfo->outOfDate)
        {
            IE_LogWarn("Startup scene '{}' is incompatible (pack version {}, expected {}), falling back to '{}'", startupSceneInfo->name, startupSceneInfo->packVersion, IEPack::PACK_VERSION_LATEST,
                       loadableScenes[0]);
        }
        else
        {
            IE_LogWarn("Startup scene '{}' not found in data/scenes, falling back to '{}'", startupSceneArg, loadableScenes[0]);
        }
        startupScene = loadableScenes[0];
    }
    ImGui_InitParams imGuiInitParams;
    imGuiInitParams.device = m_RenderDevice.GetDevice().Get();
    imGuiInitParams.queue = m_RenderDevice.GetCommandQueue().Get();
    imGuiInitParams.hwnd = m_Window.GetHwnd();
    imGuiInitParams.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    ImGui_Init(imGuiInitParams);

    RequestSceneSwitch(startupScene);

    ReloadShaders();
}

void Renderer::Terminate()
{
    WaitForGpuIdle();

    m_MeshFrameConstants.Terminate();
    m_SkyMotionPass.Terminate();
    ImGui_Shutdown();
    m_RenderDevice.Terminate();
}

void Renderer::Render()
{
    if (GetCommandLineArguments().nsight)
    {
        g_Settings.rtOmmsEnabled = false;
        g_Settings.rtUse2StateOmmRays = false;
    }

    m_CpuTimers.passCount = 0;
    m_CpuTimers.openScopeCount = 0;
    m_FrameInFlightIdx = m_RenderDevice.GetCurrentBackBufferIndex();
    ProcessPendingRuntimeChanges();
    m_Environments.UpdateFromRuntimeSettings();

    RenderDevice::PerFrameData& frameData = m_RenderDevice.GetCurrentFrameData();
    ComPtr<ID3D12GraphicsCommandList7> cmd;
    Camera::FrameData cameraFrameData;

    CPU_MARKER_BEGIN(m_CpuTimers, "Wait for GPU");
    const std::chrono::steady_clock::time_point sceneGpuWaitStart = std::chrono::steady_clock::now();
    m_RenderDevice.WaitForFrame(frameData);
    if (m_SceneGpuWorkPending)
    {
        const std::chrono::steady_clock::time_point sceneGpuWaitEnd = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] Deferred scene GPU wait: {:.3f} ms", std::chrono::duration<f64, std::milli>(sceneGpuWaitEnd - sceneGpuWaitStart).count());

        const std::chrono::steady_clock::time_point releaseStart = sceneGpuWaitEnd;
        m_Raytracing.ReleaseBuildResources();
        m_SceneUploadCommandList.Reset();
        m_SceneUploadCommandAllocator.Reset();
        m_SceneGpuWorkPending = false;
        IE_LogInfo("[Scene Timing] Deferred scene resource release: {:.3f} ms", std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - releaseStart).count());
    }
    CPU_MARKER_END(m_CpuTimers);

    CPU_MARKER_BEGIN(m_CpuTimers, "Frame Setup");
    BeginFrame(frameData, cmd, cameraFrameData);
    CPU_MARKER_END(m_CpuTimers);

    SceneFrameUpdate::UpdateInput sceneUpdateInput{m_SceneResources, m_Raytracing, cameraFrameData, cmd, m_Window.GetFrameTimeMs() * 0.001f, m_Window.GetAspectRatio(), m_CpuTimers};
    m_SceneFrameUpdate.Update(sceneUpdateInput);
    const Vector<Primitive>& scenePrimitives = m_SceneResources.GetPrimitives();

    CPU_MARKER_BEGIN(m_CpuTimers, "Render Pass Recording");
    const D3D12_GPU_VIRTUAL_ADDRESS frameCbGpuAddress = m_MeshFrameConstants.GetGpuAddress(m_FrameInFlightIdx);
    const PrimitiveBuckets& primitiveBuckets = m_SceneFrameUpdate.GetPrimitiveBuckets();
    m_DepthPrePass.Pass(cmd, frameData.gpuTimers, primitiveBuckets, scenePrimitives, m_FrameInFlightIdx, frameCbGpuAddress);
    DepthTexture& depth = m_DepthPrePass.GetDepthTexture(m_FrameInFlightIdx);
    m_GBufferPass.Pass(cmd, frameData.gpuTimers, m_BindlessHeaps, primitiveBuckets, scenePrimitives, depth, m_FrameInFlightIdx, frameCbGpuAddress);
    GBuffer& gbuffer = m_GBufferPass.GetGBuffer(m_FrameInFlightIdx);
    m_SkyMotionPass.Pass(cmd, frameData.gpuTimers, m_FrameInFlightIdx, cameraFrameData, gbuffer.motionVector.rtv, gbuffer.motionVector, depth.srvIndex, m_BindlessHeaps);

    DLSSRRGuidePass::PassInput dlssrrGuideInput{cameraFrameData, depth, gbuffer};
    dlssrrGuideInput.renderSize = m_FrameResolution.renderSize;
    dlssrrGuideInput.frameInFlightIdx = m_FrameInFlightIdx;
    m_DLSSRRGuidePass.Pass(cmd, frameData.gpuTimers, m_BindlessHeaps, dlssrrGuideInput);

    m_ProceduralSkyPass.Pass(cmd, frameData.gpuTimers, m_Environments.GetCurrentEnvironment(), m_BindlessHeaps);
    Pass_PathTrace(cmd, cameraFrameData);
    Texture& pathTraceOutput = m_PathTracePass.GetOutputTexture();
    m_AutoExposure.Pass(cmd, frameData.gpuTimers, m_BindlessHeaps, pathTraceOutput, pathTraceOutput.srvIndex, depth.srvIndex, m_FrameResolution.renderSize, m_Window.GetFrameTimeMs());

    UpscalePass::PassInput upscaleInput{
        pathTraceOutput,
        m_PathTracePass.GetHitDistanceTexture(),
        m_DLSSRRGuidePass.GetDiffuseAlbedoGuide(m_FrameInFlightIdx),
        m_DLSSRRGuidePass.GetSpecularAlbedoGuide(m_FrameInFlightIdx),
        m_AutoExposure.GetFinalExposureTexture(),
        depth,
        gbuffer,
    };
    upscaleInput.renderSize = m_FrameResolution.renderSize;
    upscaleInput.presentSize = m_FrameResolution.presentSize;
    upscaleInput.invView = cameraFrameData.invView;
    upscaleInput.mode = m_DLSSMode;
    upscaleInput.frameInFlightIdx = m_FrameInFlightIdx;
    upscaleInput.streamlineFrameIndex = m_StreamlineFrameIndex;
    m_UpscalePass.Pass(cmd, frameData.gpuTimers, upscaleInput);
    Texture& upscaleOutput = m_UpscalePass.GetOutputTexture(m_FrameInFlightIdx);

    Bloom::PassInput bloomInput{upscaleOutput};
    bloomInput.sourceSrvIndex = upscaleOutput.srvIndex;
    bloomInput.frameInFlightIdx = m_FrameInFlightIdx;
    bloomInput.samplerIndex = m_SceneResources.GetLinearSamplerIdx();
    m_Bloom.Pass(cmd, frameData.gpuTimers, m_BindlessHeaps, bloomInput);

    ToneMap::ToneMappingPassInput tonemapInput;
    tonemapInput.viewport = m_PresentViewport;
    tonemapInput.rect = m_PresentRect;
    tonemapInput.frameInFlightIdx = m_FrameInFlightIdx;
    tonemapInput.sourceTextureIndex = upscaleOutput.srvIndex;
    tonemapInput.bloomTextureIndex = m_Bloom.GetOutputTexture(m_FrameInFlightIdx).srvIndex;
    tonemapInput.exposureTextureIndex = m_AutoExposure.GetFinalExposureTextureSrvIndex();
    tonemapInput.samplerIndex = m_SceneResources.GetLinearSamplerIdx();
    m_ToneMap.PassToneMapping(cmd, frameData.gpuTimers, m_BindlessHeaps, tonemapInput);
    CPU_MARKER_END(m_CpuTimers);

    Timings_CollectCpu(m_CpuTimers, m_CpuTimingState);
    const f32 frameTimeMs = m_Window.GetFrameTimeMs();
    Timings_UpdateAverages(m_CpuTimingState, frameTimeMs, g_Settings.timingAverageWindowMs);
    m_FrameTimingState.lastCount = 1;
    m_FrameTimingState.last[0].name = "Frame Time";
    m_FrameTimingState.last[0].ms = frameTimeMs;
    Timings_UpdateAverages(m_FrameTimingState, frameTimeMs, g_Settings.timingAverageWindowMs);
    Pass_ImGui(cmd, cameraFrameData);

    ToneMap::PresentCompositePassInput presentCompositeInput;
    presentCompositeInput.viewport = m_PresentViewport;
    presentCompositeInput.rect = m_PresentRect;
    presentCompositeInput.frameInFlightIdx = m_FrameInFlightIdx;
    presentCompositeInput.samplerIndex = m_SceneResources.GetLinearSamplerIdx();
    m_ToneMap.PassPresentComposite(cmd, frameData.gpuTimers, m_BindlessHeaps, presentCompositeInput);

    EndFrame(frameData, cmd);
}

void Renderer::BeginFrame(RenderDevice::PerFrameData& frameData, ComPtr<ID3D12GraphicsCommandList7>& cmd, Camera::FrameData& cameraFrameData)
{
    m_RenderDevice.ClearTrackedUploads(m_FrameInFlightIdx);

    if (m_PendingShaderReload)
    {
        g_Stats.shadersCompilationSuccess = true;
        ReloadShaders();
        m_PendingShaderReload = false;
    }

    Timings_CollectGpu(frameData.gpuTimers, m_GpuTimingState);
    Timings_UpdateAverages(m_GpuTimingState, m_Window.GetFrameTimeMs(), g_Settings.timingAverageWindowMs);
    frameData.gpuTimers.passCount = 0;
    frameData.gpuTimers.nextIdx = 0;

    f32 jitterNormX = 0.0f;
    f32 jitterNormY = 0.0f;
    if (Streamline::IsEnabled())
    {
        const u32 jitterPhaseCount = TemporalJitter::GetDLSSJitterPhaseCount(m_DLSSMode);
        const TemporalJitter::Sample jitter = TemporalJitter::ComputeHaltonJitter(m_FrameIndex, m_FrameResolution.renderSize.x, m_FrameResolution.renderSize.y, jitterPhaseCount);
        const f32 jitterScale = g_Settings.dlssJitterScale;
        jitterNormX = jitter.jitterNormX * jitterScale;
        jitterNormY = jitter.jitterNormY * jitterScale;
    }

    Camera& camera = m_Camera;
    camera.ConfigurePerspective(m_Window.GetAspectRatio(), IE_ToRadians(g_Settings.cameraFov), IE_ToRadians(g_Settings.cameraFrustumCullingFov), 0.1f, jitterNormX, jitterNormY);
    camera.BuildFrameData();

    cameraFrameData = camera.GetFrameData();

    const f32 jitterPxX = jitterNormX * 0.5f * static_cast<f32>(m_FrameResolution.renderSize.x);
    const f32 jitterPxY = -jitterNormY * 0.5f * static_cast<f32>(m_FrameResolution.renderSize.y);

    if (Streamline::IsEnabled())
    {
        DLSS::CommonConstantsInput dlssConstantsInput{cameraFrameData};
        dlssConstantsInput.streamlineFrameIndex = m_StreamlineFrameIndex;
        dlssConstantsInput.cameraFov = IE_ToRadians(g_Settings.cameraFov);
        dlssConstantsInput.cameraAspect = m_Window.GetAspectRatio();
        dlssConstantsInput.jitterOffsetX = jitterPxX;
        dlssConstantsInput.jitterOffsetY = jitterPxY;
        dlssConstantsInput.reset = m_FrameIndex == 0;
        DLSS::SubmitCommonConstants(dlssConstantsInput);
    }

    MeshFrameConstants::UploadInput constantsInput{cameraFrameData};
    constantsInput.renderSize = m_FrameResolution.renderSize;
    constantsInput.presentSize = m_FrameResolution.presentSize;
    constantsInput.frameInFlightIdx = m_FrameInFlightIdx;
    constantsInput.gpuFrustumCullingEnabled = g_Settings.gpuFrustumCulling;
    constantsInput.gpuBackfaceCullingEnabled = g_Settings.gpuBackfaceCulling;
    m_MeshFrameConstants.Upload(constantsInput);

    IE_Check(frameData.commandAllocator->Reset());
    IE_Check(frameData.cmd->Reset(frameData.commandAllocator.Get(), nullptr));
    cmd = frameData.cmd;

    cmd->SetDescriptorHeaps(m_BindlessHeaps.GetDescriptorHeaps().size(), m_BindlessHeaps.GetDescriptorHeaps().data());
    cmd->RSSetViewports(1, &m_RenderViewport);
    cmd->RSSetScissorRects(1, &m_RenderRect);
}

void Renderer::Pass_PathTrace(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Camera::FrameData& cameraFrameData)
{
    const DepthTexture& depth = m_DepthPrePass.GetDepthTexture(m_FrameInFlightIdx);
    const GBuffer& gbuffer = m_GBufferPass.GetGBuffer(m_FrameInFlightIdx);

    PathTracePass::PassInput pathTraceInput{cameraFrameData, depth, gbuffer, m_Environments.GetCurrentEnvironment()};
    pathTraceInput.renderSize = m_FrameResolution.renderSize;
    pathTraceInput.frameIndex = m_FrameIndex;
    pathTraceInput.tlasSrvIndex = m_Raytracing.GetTlasSrvIndex();
    pathTraceInput.rtPrimInfoBufferIndex = m_Raytracing.GetRTPrimInfoBufferSrvIndex();
    pathTraceInput.materialsBufferIndex = m_SceneResources.GetMaterialsBuffer()->srvIndex;
    pathTraceInput.skyCubeIndex = m_ProceduralSkyPass.GetSkyCubeSrvIndex();
    pathTraceInput.samplerIndex = m_SceneResources.GetLinearSamplerIdx();
    m_PathTracePass.Pass(cmd, m_RenderDevice.GetCurrentFrameData().gpuTimers, m_BindlessHeaps, pathTraceInput);
}

void Renderer::Pass_ImGui(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Camera::FrameData& cameraFrameData)
{
    RenderDevice::PerFrameData& frameData = m_RenderDevice.GetCurrentFrameData();
    RenderTarget& uiRt = m_ToneMap.GetUiRenderTarget(m_FrameInFlightIdx);
    const Texture& pathTraceOutput = m_PathTracePass.GetOutputTexture();
    const Texture& pathTraceHitDistance = m_PathTracePass.GetHitDistanceTexture();
    const Texture& rrDiffuseAlbedoGuide = m_DLSSRRGuidePass.GetDiffuseAlbedoGuide(m_FrameInFlightIdx);
    const Texture& rrSpecularAlbedoGuide = m_DLSSRRGuidePass.GetSpecularAlbedoGuide(m_FrameInFlightIdx);
    const DepthTexture& depth = m_DepthPrePass.GetDepthTexture(m_FrameInFlightIdx);
    const GBuffer& gbuffer = m_GBufferPass.GetGBuffer(m_FrameInFlightIdx);

    UiPass::CommonInput commonInput{*this, m_Window, m_SceneLibrary, m_SceneResources, m_Environments, cameraFrameData};
    commonInput.dlssMode = m_PendingDLSSMode;
    commonInput.frameGenerationEnabled = m_PendingFrameGenerationEnabled;
    commonInput.frameGenerationPresentedFrames = m_FrameGenerationPass.GetPresentedFrames(m_PendingFrameGenerationEnabled, m_StreamlineFrameIndex);

    UiPass::PassInput input{commonInput, uiRt,  m_PresentViewport, m_PresentRect,        m_GpuTimingState,     m_CpuTimingState,      g_Settings.timingAverageWindowMs,
                            gbuffer,     depth, pathTraceOutput,   pathTraceHitDistance, rrDiffuseAlbedoGuide, rrSpecularAlbedoGuide, m_UpscalePass.GetOutputTexture(m_FrameInFlightIdx)};
    input.frameTimeMs = Timings_ComputeAverageWindowMs(m_FrameTimingState, m_FrameTimingState.last[0].name, g_Settings.timingAverageWindowMs);
    m_UiPass.Pass(cmd, frameData.gpuTimers, input);
}

void Renderer::EndFrame(const RenderDevice::PerFrameData& frameData, const ComPtr<ID3D12GraphicsCommandList7>& cmd)
{
    if (frameData.gpuTimers.nextIdx)
    {
        cmd->ResolveQueryData(frameData.gpuTimers.heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, frameData.gpuTimers.nextIdx, frameData.gpuTimers.readback.Get(), 0);
    }

    const DepthTexture& depth = m_DepthPrePass.GetDepthTexture(m_FrameInFlightIdx);
    const GBuffer& gbuffer = m_GBufferPass.GetGBuffer(m_FrameInFlightIdx);
    RenderTarget& hudlessRt = m_ToneMap.GetHudlessRenderTarget(m_FrameInFlightIdx);
    RenderTarget& uiRt = m_ToneMap.GetUiRenderTarget(m_FrameInFlightIdx);
    RenderTarget& backBufferRt = m_ToneMap.GetBackBufferRenderTarget(m_FrameInFlightIdx);
    FrameGenerationPass::FrameInput frameGenerationInput{depth, gbuffer, hudlessRt, uiRt, backBufferRt};
    frameGenerationInput.renderSize = m_FrameResolution.renderSize;
    frameGenerationInput.presentSize = m_FrameResolution.presentSize;
    frameGenerationInput.streamlineFrameIndex = m_StreamlineFrameIndex;
    frameGenerationInput.enabled = m_FrameGenerationEnabled;
    m_FrameGenerationPass.SubmitFrame(cmd, frameGenerationInput);

    backBufferRt.Transition(cmd, D3D12_RESOURCE_STATE_PRESENT);

    m_RenderDevice.ExecuteFrame(frameData, cmd, m_StreamlineFrameIndex);
    m_StreamlineFrameIndex++;
    m_FrameIndex++;
}

void Renderer::WaitForGpuIdle()
{
    m_RenderDevice.WaitForGpuIdle();
}

void Renderer::ReloadShaders()
{
    WaitForGpuIdle();

    IE_LogInfo("Reloading shaders...");
    Shader::ResetReloadStats();

    Vector<String> globalDefines;
    PipelineHelpers::ReloadFullscreenTriangleVertexShader(globalDefines);
    Shader::ReloadOrCreate(m_MeshAmplificationShader, IE_SHADER_TYPE_AMPLIFICATION, "systems/gbuffer/gbuffer.as.hlsl", globalDefines);
    m_DepthPrePass.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines, m_MeshAmplificationShader);
    m_GBufferPass.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines, m_MeshAmplificationShader);
    m_DLSSRRGuidePass.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);
    m_ProceduralSkyPass.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);
    m_AutoExposure.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);
    m_SkyMotionPass.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);
    m_Bloom.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);
    m_ToneMap.CreatePipelines(m_RenderDevice.GetDevice(), globalDefines);

    m_PathTracePass.CreatePipelines(m_RenderDevice.GetDevice());
    m_ProceduralSkyPass.MarkDirty();

    const Shader::ReloadStats reloadStats = Shader::GetReloadStats();
    IE_LogInfo("Shader reload done. Reloaded {}/{} (skipped {}, failed {}).", reloadStats.reloaded, reloadStats.total, reloadStats.skipped, reloadStats.failed);
}

void Renderer::SetRenderAndPresentSize()
{
    m_FrameResolution.presentSize = m_Window.GetResolution();

    if (!Streamline::IsEnabled())
    {
        m_FrameResolution.renderSize = m_FrameResolution.presentSize;
    }
    else
    {
        DLSS::OptimalSettings dlssSettings;
        DLSS::GetOptimalSettings(m_FrameResolution.presentSize.x, m_FrameResolution.presentSize.y, m_DLSSMode, dlssSettings);
        m_FrameResolution.renderSize.x = dlssSettings.renderWidth;
        m_FrameResolution.renderSize.y = dlssSettings.renderHeight;
    }

    m_PresentViewport.TopLeftX = 0.f;
    m_PresentViewport.TopLeftY = 0.f;
    m_PresentViewport.Width = static_cast<f32>(m_FrameResolution.presentSize.x);
    m_PresentViewport.Height = static_cast<f32>(m_FrameResolution.presentSize.y);
    m_PresentViewport.MinDepth = 0.f;
    m_PresentViewport.MaxDepth = 1.f;

    m_PresentRect.left = 0;
    m_PresentRect.top = 0;
    m_PresentRect.right = static_cast<i32>(m_FrameResolution.presentSize.x);
    m_PresentRect.bottom = static_cast<i32>(m_FrameResolution.presentSize.y);

    m_RenderViewport.TopLeftX = 0.f;
    m_RenderViewport.TopLeftY = 0.f;
    m_RenderViewport.Width = static_cast<f32>(m_FrameResolution.renderSize.x);
    m_RenderViewport.Height = static_cast<f32>(m_FrameResolution.renderSize.y);
    m_RenderViewport.MinDepth = 0.f;
    m_RenderViewport.MaxDepth = 1.f;

    m_RenderRect.left = 0;
    m_RenderRect.top = 0;
    m_RenderRect.right = static_cast<i32>(m_FrameResolution.renderSize.x);
    m_RenderRect.bottom = static_cast<i32>(m_FrameResolution.renderSize.y);
}

void Renderer::InvalidateRuntimeDescriptorIndices()
{
    m_DepthPrePass.InvalidateDescriptorIndices();
    m_GBufferPass.InvalidateDescriptorIndices();
    m_UpscalePass.InvalidateDescriptorIndices();

    m_DLSSRRGuidePass.InvalidateDescriptorIndices();
    m_ToneMap.InvalidateDescriptorIndices();
    m_Bloom.InvalidateDescriptorIndices();
    m_AutoExposure.InvalidateDescriptorIndices();
    m_PathTracePass.InvalidateDescriptorIndices();
}

void Renderer::PrepareRuntimeReload()
{
    WaitForGpuIdle();
    ImGui_ResetDebugTextureCache();

    Timings_ResetAverages(m_GpuTimingState);
    Timings_ResetAverages(m_CpuTimingState);
    Timings_ResetAverages(m_FrameTimingState);
    for (RenderDevice::PerFrameData& frameData : m_RenderDevice.GetAllFrameData())
    {
        frameData.gpuTimers.passCount = 0;
        frameData.gpuTimers.nextIdx = 0;
    }
}

void Renderer::RecreateRuntimeFrameResources(const bool recreateSkyCube)
{
    SetRenderAndPresentSize();
    m_ToneMap.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.presentSize);
    m_DepthPrePass.CreateResources(m_RenderDevice, m_FrameResolution.renderSize);
    m_DepthPrePass.CreateDepthSRVs(m_BindlessHeaps);
    m_UpscalePass.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.presentSize);
    m_Bloom.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.presentSize);
    m_GBufferPass.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.renderSize);
    m_DLSSRRGuidePass.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.renderSize);
    if (recreateSkyCube)
    {
        m_ProceduralSkyPass.CreateResources(m_RenderDevice.GetDevice(), m_BindlessHeaps);
    }
    m_AutoExposure.CreateResources(m_RenderDevice, m_BindlessHeaps);
    m_SkyMotionPass.CreateResources(m_RenderDevice.GetDevice());
}

void Renderer::ReloadRuntimeAndScene(const String& sceneFile)
{
    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    PrepareRuntimeReload();
    logStep("Prepare runtime reload");

    m_BindlessHeaps.ResetAll();
    InvalidateRuntimeDescriptorIndices();
    m_RenderDevice.ClearAllTrackedUploads();
    logStep("Reset descriptor heaps and tracked uploads");

    m_SceneResources.Reset();
    m_SceneFrameUpdate.Reset();
    logStep("Reset previous scene resources");

    RecreateRuntimeFrameResources(true);
    logStep("Recreate runtime frame resources");

    LoadScene(sceneFile);
    logStep("Load scene");

    IE_LogInfo("[Scene Timing] Reload '{}' total: {:.3f} ms", sceneFile, std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

void Renderer::ReloadRuntimeForUpscalingConfigChange()
{
    PrepareRuntimeReload();
    RecreateRuntimeFrameResources(false);

    m_PathTracePass.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.renderSize);

    m_Camera.ResetHistory();
    m_FrameIndex = 0;
}

void Renderer::LoadScene(const String& sceneFile)
{
    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    const String resolvedScene = m_SceneLibrary.ResolveSceneName(sceneFile);
    if (!m_Environments.SetCurrentEnvironmentByName(resolvedScene))
    {
        m_Environments.SetCurrentEnvironmentByName("Afternoon");
    }

    Camera& camera = m_Camera;
    camera.LoadSceneConfig(resolvedScene);
    camera.ResetHistory();
    logStep("Configure scene environment and camera");

    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();
    IE_Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_SceneUploadCommandAllocator)));
    IE_Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_SceneUploadCommandAllocator.Get(), nullptr, IID_PPV_ARGS(&m_SceneUploadCommandList)));

    ComPtr<ID3D12GraphicsCommandList7> cmd = m_SceneUploadCommandList;
    const auto descriptorHeaps = m_BindlessHeaps.GetDescriptorHeaps();
    cmd->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());
    logStep("Prepare scene upload command list");

    const LoadedScene scene = SceneLoader::Load(resolvedScene);
    logStep("Load packed scene");

    m_SceneResources.ImportScene(scene, cmd);
    logStep("Import scene GPU resources");

    m_RenderDevice.ExecuteCommandList(cmd);
    logStep("Submit scene uploads");

    const Vector<RTInstance> rtInstances = m_SceneResources.BuildRTInstances();
    logStep("Build ray tracing instances");

    m_FrameInFlightIdx = m_RenderDevice.GetCurrentBackBufferIndex();
    RenderDevice::PerFrameData& frameData = m_RenderDevice.GetCurrentFrameData();
    IE_Check(frameData.commandAllocator->Reset());
    IE_Check(frameData.cmd->Reset(frameData.commandAllocator.Get(), nullptr));
    cmd = frameData.cmd;
    cmd->SetDescriptorHeaps(static_cast<UINT>(descriptorHeaps.size()), descriptorHeaps.data());

    m_Raytracing.Init(cmd, m_SceneResources.GetPrimitives(), scene.primitives, rtInstances);
    logStep("Record ray tracing structures");

    m_PathTracePass.CreateResources(m_RenderDevice, m_BindlessHeaps, m_FrameResolution.renderSize);
    logStep("Create path tracing resources");

    m_RenderDevice.ExecuteAndSignal(frameData, cmd);
    m_SceneGpuWorkPending = true;
    logStep("Submit ray tracing builds");

    m_SceneLibrary.SetCurrentSceneFile(resolvedScene);
    m_SceneFrameUpdate.Reset();
    m_FrameIndex = 0;
    logStep("Finalize scene state");
    IE_LogInfo("[Scene Timing] LoadScene '{}' total: {:.3f} ms", resolvedScene, std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

void Renderer::ProcessPendingRuntimeChanges()
{
    const bool hasSceneSwitch = !m_RequestedSceneFile.empty();
    const bool hasDLSSModeChange = m_PendingDLSSMode != m_DLSSMode;
    const bool hasFrameGenerationChange = m_PendingFrameGenerationEnabled != m_FrameGenerationEnabled;
    if (!hasSceneSwitch && !hasDLSSModeChange && !hasFrameGenerationChange)
    {
        return;
    }

    if (!hasSceneSwitch)
    {
        m_DLSSMode = m_PendingDLSSMode;
        m_FrameGenerationEnabled = m_PendingFrameGenerationEnabled;

        if (m_SceneLibrary.GetCurrentSceneFile().empty())
        {
            return;
        }

        if (hasDLSSModeChange)
        {
            IE_LogInfo("Reloading runtime resources after DLSS mode change.");
            ReloadRuntimeForUpscalingConfigChange();
        }
        return;
    }

    const String targetScene = m_RequestedSceneFile;
    m_RequestedSceneFile.clear();
    m_DLSSMode = m_PendingDLSSMode;
    m_FrameGenerationEnabled = m_PendingFrameGenerationEnabled;
    IE_LogInfo("Switching scene to '{}'", targetScene);
    ReloadRuntimeAndScene(targetScene);
    IE_LogInfo("Scene loaded: '{}'", m_SceneLibrary.GetCurrentSceneFile());
}

u32 Renderer::GetStreamlineFrameIndex() const
{
    return m_StreamlineFrameIndex;
}

void Renderer::RequestShaderReload()
{
    m_PendingShaderReload = true;
}

void Renderer::RequestSceneSwitch(const String& sceneFile)
{
    const SceneUtils::SceneListEntry* scene = m_SceneLibrary.FindScene(sceneFile);
    if (scene == nullptr)
    {
        return;
    }

    if (scene->outOfDate)
    {
        IE_LogWarn("Scene '{}' is incompatible (pack version {}, expected {}). Repack it with a scene packer that produces version {}.", scene->name, scene->packVersion, IEPack::PACK_VERSION_LATEST,
                   IEPack::PACK_VERSION_LATEST);
        return;
    }

    if (scene->name == m_SceneLibrary.GetCurrentSceneFile() || scene->name == m_RequestedSceneFile)
    {
        return;
    }

    m_RequestedSceneFile = scene->name;
    IE_LogInfo("Queued scene switch to '{}'", m_RequestedSceneFile);
}

void Renderer::RequestDLSSMode(DLSS::Mode mode)
{
    if (mode == m_PendingDLSSMode)
    {
        return;
    }

    m_PendingDLSSMode = mode;
    IE_LogInfo("Queued DLSS mode change.");
}

void Renderer::RequestFrameGenerationEnabled(const bool enabled)
{
    if (enabled && !Streamline::IsDLSSGAvailable())
    {
        if (!GetCommandLineArguments().nsight)
        {
            IE_LogFatal("DLSS Frame Generation is mandatory but unavailable.");
            IE_Assert(false);
        }

        IE_LogWarn("DLSS Frame Generation is disabled in Nsight mode.");
        return;
    }

    if (enabled == m_PendingFrameGenerationEnabled)
    {
        return;
    }

    m_PendingFrameGenerationEnabled = enabled;
    IE_LogInfo("Queued DLSS Frame Generation mode change.");
}

Camera& Renderer::GetCamera()
{
    return m_Camera;
}
