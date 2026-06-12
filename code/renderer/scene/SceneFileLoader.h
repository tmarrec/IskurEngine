// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/IskurPackFormat.h"

#include <filesystem>

struct MappedSceneFile;

struct SceneFileData
{
    SharedPtr<MappedSceneFile> mappedFile;
    const u8* fileData = nullptr;
    u64 fileSize = 0;

    // Geometry blob ranges in fileData.
    u64 vertBlobOffset = 0;
    u64 vertBlobSize = 0;
    u64 idxBlobOffset = 0;
    u64 idxBlobSize = 0;
    u64 mshlBlobOffset = 0;
    u64 mshlBlobSize = 0;
    u64 mlvtBlobOffset = 0;
    u64 mlvtBlobSize = 0;
    u64 mltrBlobOffset = 0;
    u64 mltrBlobSize = 0;
    u64 mlbdBlobOffset = 0;
    u64 mlbdBlobSize = 0;
    Vector<i32> ommIndices;
    Vector<IEPack::OpacityMicromapDescRecord> ommDescs;
    u64 ommDataBlobOffset = 0;
    u64 ommDataBlobSize = 0;

    // Primitive table from the pack file
    Vector<IEPack::PrimRecord> prims;

    // Texture table, subresource layout, and texture blob range in fileData.
    Vector<IEPack::TextureRecord> texTable;
    Vector<IEPack::TextureSubresourceRecord> texSubresources;
    u64 texBlobOffset = 0;
    u64 texBlobSize = 0;

    // Other data tables
    Vector<D3D12_SAMPLER_DESC> samplers;
    Vector<IEPack::MaterialRecord> materials;
    Vector<IEPack::InstanceRecord> instances;

    const u8* VertBlob() const
    {
        return vertBlobSize ? fileData + vertBlobOffset : nullptr;
    }
    const u8* IdxBlob() const
    {
        return idxBlobSize ? fileData + idxBlobOffset : nullptr;
    }
    const u8* MshlBlob() const
    {
        return mshlBlobSize ? fileData + mshlBlobOffset : nullptr;
    }
    const u8* MlvtBlob() const
    {
        return mlvtBlobSize ? fileData + mlvtBlobOffset : nullptr;
    }
    const u8* MltrBlob() const
    {
        return mltrBlobSize ? fileData + mltrBlobOffset : nullptr;
    }
    const u8* MlbdBlob() const
    {
        return mlbdBlobSize ? fileData + mlbdBlobOffset : nullptr;
    }
    const u8* OmmDataBlob() const
    {
        return ommDataBlobSize ? fileData + ommDataBlobOffset : nullptr;
    }
    const u8* TexBlob() const
    {
        return texBlobSize ? fileData + texBlobOffset : nullptr;
    }
};

SceneFileData LoadSceneFile(const std::filesystem::path& packFile);
