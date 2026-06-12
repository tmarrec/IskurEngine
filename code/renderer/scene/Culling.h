// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/scene/Primitive.h"
#include "renderer/scene/RenderSceneTypes.h"

struct CpuTimers;

using PrimitiveBucketRow = Array<Vector<PrimitiveRenderData>, CullMode_Count>;
using PrimitiveBuckets = Array<PrimitiveBucketRow, AlphaMode_Count>;

struct BuildParams
{
    const Vector<Primitive>* primitives = nullptr;
    const Vector<Material>* materials = nullptr;
    const Vector<InstanceData>* instances = nullptr;
    const XMFLOAT4X4* view = nullptr;
    f32 nearPlane = 0.0f;
    f32 frustumCullFovDeg = 0.0f;
    f32 aspectRatio = 0.0f;
    bool cpuFrustumCullingEnabled = false;
    bool debugMeshletColorEnabled = false;
    u32 materialsBufferSrvIndex = 0u;
    CpuTimers* cpuTimers = nullptr;
};

class Culling
{
  public:
    void Reset();
    void Build(const BuildParams& params);
    const PrimitiveBuckets& GetPrimitiveBuckets() const;

  private:
    PrimitiveBuckets m_PrimitiveBuckets{};
    Vector<XMFLOAT4X4> m_PrevInstanceWorlds;
};
