// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/MathUtils.h"
#include "renderer/scene/Primitive.h"

namespace MeshPassHelpers
{
inline void DrawPrimitiveRenderData(const ComPtr<ID3D12GraphicsCommandList7>& cmd, const Vector<Primitive>& primitives, const Vector<PrimitiveRenderData>& primitivesRenderData)
{
    for (const PrimitiveRenderData& primitiveRenderData : primitivesRenderData)
    {
        cmd->SetGraphicsRoot32BitConstants(0, sizeof(primitiveRenderData.primConstants) / sizeof(u32), &primitiveRenderData.primConstants, 0);
        cmd->DispatchMesh(IE_DivRoundUp(primitives[primitiveRenderData.primIndex].meshletCount, 32), 1, 1);
    }
}
} // namespace MeshPassHelpers
