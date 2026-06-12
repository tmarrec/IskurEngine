// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/IskurPackFormat.h"
#include "tools/IskurScenePacker/OpacityMicromapPacker.h"

#include <fastgltf/types.hpp>
#include <filesystem>

struct IskurMeshlet
{
    u32 vertexOffset;
    u32 triangleOffset;
    u16 vertexCount;
    u16 triangleCount;
};

struct MeshPackData
{
    Vector<IEPack::PrimRecord> primitives;
    Vector<Vertex> vertices;
    Vector<u32> indices;
    Vector<IskurMeshlet> meshlets;
    Vector<u32> meshletVertices;
    Vector<u8> meshletTriangles;
    Vector<MeshletBounds> meshletBounds;
    OpacityMicromapPackData opacityMicromaps;
    Vector<IEPack::InstanceRecord> instances;
};

MeshPackData BuildMeshPackData(const std::filesystem::path& glbPath, const fastgltf::Asset& asset);
