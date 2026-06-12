// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/core/Buffer.h"
#include "renderer/scene/RenderSceneTypes.h"
#include "shaders/CPUGPU.h"

struct Primitive
{
    // GPU buffers
    SharedPtr<Buffer> vertices; // stride sizeof(Vertex)
    SharedPtr<Buffer> meshlets; // bytes
    SharedPtr<Buffer> mlVerts;  // u32
    SharedPtr<Buffer> mlTris;   // bytes
    SharedPtr<Buffer> mlBounds; // sizeof(MeshletBounds)

    u64 vertexByteOffset = 0;
    u64 indexByteOffset = 0;
    u32 meshletByteOffset = 0;
    u32 meshletTriangleByteOffset = 0;
    u32 meshletCount = 0;
    XMFLOAT3 localBoundsCenter = {0.0f, 0.0f, 0.0f};
    f32 localBoundsRadius = 0.0f;
    u32 materialIndex = 0;
    u32 alphaMode = AlphaMode_Opaque;

    // BLAS resources
    SharedPtr<Buffer> blas;
    u64 blasByteOffset = 0;
    u64 ommIndexByteOffset = 0;
    u64 ommDescByteOffset = 0;
    u64 ommDataByteOffset = 0;
    u64 ommArrayByteOffset = UINT64_MAX;

    SharedPtr<Buffer> rtIndices;
};
