// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/SceneFrameUpdate.h"

#include "renderer/core/RuntimeState.h"
#include "renderer/core/Timings.h"
#include "renderer/scene/Raytracing.h"
#include "renderer/scene/SceneResources.h"

void SceneFrameUpdate::Reset()
{
    m_Culling.Reset();
    m_DebugInstanceMotion.Reset();
}

void SceneFrameUpdate::Update(const UpdateInput& input)
{
    CPU_MARKER_BEGIN(input.cpuTimers, "Instance Motion");
    m_DebugInstanceMotion.Update(input.sceneResources, input.deltaTimeSeconds);
    CPU_MARKER_END(input.cpuTimers);

    const bool updateInstances = input.sceneResources.AreInstancesDirty();
    const Vector<Primitive>& scenePrimitives = input.sceneResources.GetPrimitives();
    const Vector<Material>& sceneMaterials = input.sceneResources.GetMaterials();
    const Vector<InstanceData>& sceneInstances = input.sceneResources.GetInstances();
    const SharedPtr<Buffer>& materialsBuffer = input.sceneResources.GetMaterialsBuffer();

    BuildParams cullingParams;
    cullingParams.primitives = &scenePrimitives;
    cullingParams.materials = &sceneMaterials;
    cullingParams.instances = &sceneInstances;
    cullingParams.view = &input.cameraFrameData.view;
    cullingParams.nearPlane = input.cameraFrameData.znearfar.x;
    cullingParams.frustumCullFovDeg = g_Settings.cameraFrustumCullingFov;
    cullingParams.aspectRatio = input.aspectRatio;
    cullingParams.cpuFrustumCullingEnabled = g_Settings.cpuFrustumCulling;
    cullingParams.debugMeshletColorEnabled = g_Settings.debugMeshletColor;
    cullingParams.materialsBufferSrvIndex = materialsBuffer->srvIndex;
    cullingParams.cpuTimers = &input.cpuTimers;
    m_Culling.Build(cullingParams);

    CPU_MARKER_BEGIN(input.cpuTimers, "Ray Tracing Instance Upload");
    if (updateInstances)
    {
        const Vector<RTInstance> rtInstances = input.sceneResources.BuildRTInstances();
        if (!rtInstances.empty())
        {
            input.raytracing.UpdateInstances(input.cmd, scenePrimitives, rtInstances);
        }
        input.sceneResources.ClearInstancesDirty();
    }
    CPU_MARKER_END(input.cpuTimers);
}

const PrimitiveBuckets& SceneFrameUpdate::GetPrimitiveBuckets() const
{
    return m_Culling.GetPrimitiveBuckets();
}
