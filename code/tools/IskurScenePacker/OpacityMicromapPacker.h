// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/IskurPackFormat.h"
#include "shaders/CPUGPU.h"

#include <fastgltf/types.hpp>
#include <filesystem>

struct OpacityMicromapPackData
{
    Vector<i32> indices;
    Vector<IEPack::OpacityMicromapDescRecord> descs;
    Vector<u8> data;

    u32 maskedPrimitiveCount = 0;
    u64 entryCount = 0;
    u64 dataBytesBeforeCompaction = 0;
    u64 dataBytesAfterCompaction = 0;
};

class OpacityMicromapPacker
{
  public:
    OpacityMicromapPacker(const std::filesystem::path& glbPath, const fastgltf::Asset& asset);

    void BuildPrimitive(u32 materialIndex, size_t meshIndex, size_t primitiveIndex, bool hasTexcoords, const Vector<Vertex>& vertices, const Vector<u32>& indices, IEPack::PrimRecord& outPrimitive,
                        OpacityMicromapPackData& outData) const;

  private:
    struct AlphaSource
    {
        bool enabled = false;
        u32 imageIndex = UINT32_MAX;
        u32 width = 0;
        u32 height = 0;
        u32 rowPitch = 0;
        Vector<u8> pixels;
    };

    static Vector<AlphaSource> BuildAlphaSources(const std::filesystem::path& glbPath, const fastgltf::Asset& asset);

    Vector<AlphaSource> m_AlphaSources;
};
