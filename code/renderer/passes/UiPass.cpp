// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/UiPass.h"

void UiPass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const PassInput& input)
{
    GPU_MARKER_BEGIN(cmd, gpuTimers, "UI");
    {
        input.target.Transition(cmd, D3D12_RESOURCE_STATE_RENDER_TARGET);
        constexpr FLOAT clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        cmd->ClearRenderTargetView(input.target.rtv, clearColor, 0, nullptr);
        cmd->RSSetViewports(1, &input.viewport);
        cmd->RSSetScissorRects(1, &input.rect);

        const u32 gpuTimingsCount = input.gpuTimingState.lastCount;
        for (u32 i = 0; i < gpuTimingsCount; ++i)
        {
            m_GpuTimings[i].name = input.gpuTimingState.last[i].name;
            m_GpuTimings[i].ms = Timings_ComputeAverageWindowMs(input.gpuTimingState, m_GpuTimings[i].name, input.timingWindowMs);
        }

        const u32 cpuTimingsCount = input.cpuTimingState.lastCount;
        for (u32 i = 0; i < cpuTimingsCount; ++i)
        {
            m_CpuTimings[i].name = input.cpuTimingState.last[i].name;
            m_CpuTimings[i].ms = Timings_ComputeAverageWindowMs(input.cpuTimingState, m_CpuTimings[i].name, input.timingWindowMs);
        }

        ImGui_RenderParams rp;
        rp.cmd = cmd.Get();
        rp.renderer = &input.common.renderer;
        rp.window = &input.common.window;
        rp.sceneLibrary = &input.common.sceneLibrary;
        rp.sceneResources = &input.common.sceneResources;
        rp.environments = &input.common.environments;
        rp.rtv = input.target.rtv;
        rp.dlssMode = input.common.dlssMode;
        rp.frameGenerationEnabled = input.common.frameGenerationEnabled;
        rp.frameGenerationPresentedFrames = input.common.frameGenerationPresentedFrames;
        rp.gbufferAlbedo = input.gbuffer.albedo.Get();
        rp.gbufferNormal = input.gbuffer.normal.Get();
        rp.gbufferNormalGeo = input.gbuffer.normalGeo.Get();
        rp.gbufferMaterial = input.gbuffer.material.Get();
        rp.gbufferMotion = input.gbuffer.motionVector.Get();
        rp.gbufferAO = input.gbuffer.ao.Get();
        rp.gbufferEmissive = input.gbuffer.emissive.Get();
        rp.depth = input.depth.Get();
        rp.pathTrace = input.pathTraceOutput.Get();
        rp.dlssRRDiffuseAlbedoGuide = input.dlssRRDiffuseAlbedoGuide.Get();
        rp.dlssRRSpecularAlbedoGuide = input.dlssRRSpecularAlbedoGuide.Get();
        rp.dlssRRNormalRoughnessGuide = input.gbuffer.normal.Get();
        rp.dlssRRSpecularHitDistanceGuide = input.pathTraceHitDistance.Get();
        rp.dlssRROutput = input.dlssRROutput.Get();
        rp.frame = BuildFrameStats(input.common.cameraFrameData, input.frameTimeMs);
        rp.gpuTimings = m_GpuTimings.data();
        rp.gpuTimingsCount = gpuTimingsCount;
        rp.cpuTimings = m_CpuTimings.data();
        rp.cpuTimingsCount = cpuTimingsCount;
        ImGui_Render(rp);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

ImGui_FrameStats UiPass::BuildFrameStats(const Camera::FrameData& cameraFrameData, const f64 frameTimeMs)
{
    ImGui_FrameStats frameStats;
    frameStats.frameTimeMs = frameTimeMs;
    frameStats.cameraPos[0] = cameraFrameData.position.x;
    frameStats.cameraPos[1] = cameraFrameData.position.y;
    frameStats.cameraPos[2] = cameraFrameData.position.z;
    frameStats.cameraYaw = cameraFrameData.yaw;
    frameStats.cameraPitch = cameraFrameData.pitch;
    return frameStats;
}
