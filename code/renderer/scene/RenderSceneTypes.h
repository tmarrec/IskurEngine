// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "shaders/CPUGPU.h"

enum AlphaMode : u8
{
    AlphaMode_Opaque,
    AlphaMode_Blend,
    AlphaMode_Mask,

    AlphaMode_Count,
};

enum CullMode : u8
{
    CullMode_Back,
    CullMode_None,

    CullMode_Count
};

struct PrimitiveRenderData
{
    u32 primIndex;
    PrimitiveConstants primConstants;
};

struct InstanceData
{
    u32 primIndex;
    u32 materialIndex;
    XMFLOAT4X4 world;
};

struct RTInstance
{
    u32 primIndex;
    XMFLOAT4X4 world;
};
