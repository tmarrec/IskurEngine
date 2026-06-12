// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "tools/IskurScenePacker/OpacityMicromapPacker.h"

#include "common/Asserts.h"
#include "tools/IskurScenePacker/SceneImageLoader.h"
#include "tools/IskurScenePacker/ScenePackerCommon.h"

#include <DirectXPackedVector.h>
#include <DirectXTex.h>
#include <algorithm>
#include <meshoptimizer.h>
#include <print>
#include <unordered_map>

using namespace DirectX;
using namespace IEPack;
namespace fs = std::filesystem;

namespace
{
constexpr i32 kOpacityMicromapStates = 4;
constexpr i32 kOpacityMicromapMaxLevel = 6;
constexpr f32 kOpacityMicromapTargetEdge = 3.0f;

struct DecodedRgba8Image
{
    u32 width = 0;
    u32 height = 0;
    u32 rowPitch = 0;
    Vector<u8> pixels;
};

XMFLOAT2 UnpackTexCoordHalf2(const u32 packed)
{
    const u16 ux = static_cast<u16>(packed & 0xFFFFu);
    const u16 uy = static_cast<u16>((packed >> 16) & 0xFFFFu);
    return XMFLOAT2(PackedVector::XMConvertHalfToFloat(ux), PackedVector::XMConvertHalfToFloat(uy));
}

static DecodedRgba8Image DecodeImageToRgba8(const fs::path& glbPath, const fastgltf::Asset& asset, size_t imgIndex)
{
    const fs::path baseDir = glbPath.parent_path();
    const u8* raw = nullptr;
    size_t rawSize = 0;
    Vector<u8> owned;
    if (!SceneImageLoader::LoadImageBytes(baseDir, asset, imgIndex, raw, rawSize, owned))
    {
        ScenePackerFatal("Failed to load image bytes from glTF");
    }

    ScratchImage loaded;
    const HRESULT hrDec = SceneImageLoader::LoadMemory(raw, rawSize, loaded, WIC_FLAGS_NONE);
    if (!IE_Try(hrDec))
    {
        ScenePackerFatal("Image decode failed");
    }

    const DXGI_FORMAT wantBase = DXGI_FORMAT_R8G8B8A8_UNORM;
    const Image* srcImage = loaded.GetImage(0, 0, 0);
    const TexMetadata loadedMeta = loaded.GetMetadata();
    ScratchImage converted;
    if (loadedMeta.format != wantBase)
    {
        const HRESULT hrC = Convert(loaded.GetImages(), loaded.GetImageCount(), loadedMeta, wantBase, TEX_FILTER_DEFAULT, 0.0f, converted);
        if (!IE_Try(hrC))
        {
            ScenePackerFatal("Image format conversion failed");
        }
        srcImage = converted.GetImage(0, 0, 0);
    }

    ScenePackerRequire(srcImage != nullptr, "Decoded image has no top-level surface");
    ScenePackerRequire(srcImage->width <= UINT32_MAX && srcImage->height <= UINT32_MAX, "Decoded image dimensions exceed pack format limits");
    ScenePackerRequire(srcImage->rowPitch >= srcImage->width * 4, "Decoded image row pitch is too small");

    DecodedRgba8Image out;
    out.width = static_cast<u32>(srcImage->width);
    out.height = static_cast<u32>(srcImage->height);
    out.rowPitch = out.width * 4u;
    out.pixels.resize(static_cast<size_t>(out.rowPitch) * static_cast<size_t>(out.height));
    for (u32 y = 0; y < out.height; ++y)
    {
        std::memcpy(out.pixels.data() + static_cast<size_t>(y) * out.rowPitch, srcImage->pixels + static_cast<size_t>(y) * srcImage->rowPitch, out.rowPitch);
    }

    return out;
}

static u8 QuantizeUnorm8(f32 value)
{
    const f32 clamped = std::clamp(value, 0.0f, 1.0f);
    i32 q = static_cast<i32>(std::lround(clamped * 255.0f));
    q = std::clamp(q, 0, 255);
    return static_cast<u8>(q);
}

static f32 RemapAlphaToHalfCutoff(f32 alpha, f32 alphaCutoff)
{
    const f32 cutoff = std::clamp(alphaCutoff, 0.0f, 1.0f);
    const f32 scale = 0.5f / std::max(cutoff, 1.0f - cutoff);
    const f32 bias = 0.5f - scale * cutoff;
    return std::clamp(scale * alpha + bias, 0.0f, 1.0f);
}
} // namespace

Vector<OpacityMicromapPacker::AlphaSource> OpacityMicromapPacker::BuildAlphaSources(const fs::path& glbPath, const fastgltf::Asset& asset)
{
    Vector<OpacityMicromapPacker::AlphaSource> out(asset.materials.size());
    std::unordered_map<u32, DecodedRgba8Image> imageCache;

    for (size_t i = 0; i < asset.materials.size(); ++i)
    {
        const fastgltf::Material& material = asset.materials[i];
        if (material.alphaMode == fastgltf::AlphaMode::Opaque)
        {
            continue;
        }

        if (!material.pbrData.baseColorTexture)
        {
            std::println("Error: alpha-tested material {} has no baseColor texture for OMM generation", i);
            std::exit(EXIT_FAILURE);
        }

        const size_t textureIndex = material.pbrData.baseColorTexture->textureIndex;
        if (textureIndex >= asset.textures.size())
        {
            std::println("Error: alpha-tested material {} references invalid baseColor texture {}", i, textureIndex);
            std::exit(EXIT_FAILURE);
        }

        const auto& texture = asset.textures[textureIndex];
        if (!texture.imageIndex || *texture.imageIndex >= asset.images.size())
        {
            std::println("Error: alpha-tested material {} has no usable baseColor image for OMM generation", i);
            std::exit(EXIT_FAILURE);
        }

        const u32 imageIndex = static_cast<u32>(*texture.imageIndex);
        auto cacheIt = imageCache.find(imageIndex);
        if (cacheIt == imageCache.end())
        {
            cacheIt = imageCache.emplace(imageIndex, DecodeImageToRgba8(glbPath, asset, imageIndex)).first;
        }

        const f32 alphaScale = static_cast<f32>(material.pbrData.baseColorFactor.w());
        const f32 alphaCutoff = static_cast<f32>(material.alphaCutoff);
        if (!IsFiniteF32(alphaScale) || alphaScale < 0.0f)
        {
            std::println("Error: alpha-tested material {} has invalid baseColor alpha factor {}", i, alphaScale);
            std::exit(EXIT_FAILURE);
        }
        if (!IsFiniteF32(alphaCutoff))
        {
            std::println("Error: alpha-tested material {} has invalid alphaCutoff {}", i, alphaCutoff);
            std::exit(EXIT_FAILURE);
        }

        OpacityMicromapPacker::AlphaSource& source = out[i];
        source.enabled = true;
        source.imageIndex = imageIndex;
        source.width = cacheIt->second.width;
        source.height = cacheIt->second.height;
        source.rowPitch = cacheIt->second.rowPitch;
        source.pixels = cacheIt->second.pixels;

        if (alphaScale != 1.0f || alphaCutoff != 0.5f)
        {
            for (size_t p = 3; p < source.pixels.size(); p += 4)
            {
                const f32 alpha = (static_cast<f32>(source.pixels[p]) / 255.0f) * alphaScale;
                source.pixels[p] = QuantizeUnorm8(RemapAlphaToHalfCutoff(alpha, alphaCutoff));
            }
        }
    }

    return out;
}

OpacityMicromapPacker::OpacityMicromapPacker(const fs::path& glbPath, const fastgltf::Asset& asset) : m_AlphaSources(BuildAlphaSources(glbPath, asset))
{
}

void OpacityMicromapPacker::BuildPrimitive(const u32 materialIndex, const size_t meshIdx, const size_t primIdx, const bool hasTexcoords, const Vector<Vertex>& outVertices,
                                           const Vector<u32>& outIndices, PrimRecord& outPrim, OpacityMicromapPackData& outData) const
{
    if (materialIndex >= m_AlphaSources.size())
    {
        return;
    }

    const AlphaSource& source = m_AlphaSources[materialIndex];
    if (!source.enabled)
    {
        return;
    }

    if (!hasTexcoords)
    {
        std::println("Error: masked primitive mesh={} prim={} has no TEXCOORD_0 required for OMM generation", meshIdx, primIdx);
        std::exit(EXIT_FAILURE);
    }

    ScenePackerRequire((outIndices.size() % 3) == 0, "Primitive OMM index count must be divisible by 3");
    ScenePackerRequire(outIndices.size() / 3 <= UINT32_MAX, "Primitive triangle count exceeds OMM pack format limits");
    ScenePackerRequire(outData.indices.size() <= UINT32_MAX, "Scene OMM index table exceeds pack format limits");
    ScenePackerRequire(outData.descs.size() <= UINT32_MAX, "Scene OMM descriptor table exceeds pack format limits");
    ScenePackerRequire(outData.data.size() <= UINT64_MAX, "Scene OMM data blob exceeds pack format limits");

    Vector<XMFLOAT2> ommUvs(outVertices.size());
    for (size_t i = 0; i < outVertices.size(); ++i)
    {
        ommUvs[i] = UnpackTexCoordHalf2(outVertices[i].texCoordPacked);
    }

    const size_t triangleCount = outIndices.size() / 3;
    Vector<u8> levels(triangleCount);
    Vector<u32> sources(triangleCount);
    Vector<i32> ommIndices(triangleCount);
    const size_t ommCount = meshopt_opacityMapMeasure(levels.data(), sources.data(), ommIndices.data(), outIndices.data(), outIndices.size(), reinterpret_cast<const f32*>(ommUvs.data()),
                                                      ommUvs.size(), sizeof(XMFLOAT2), source.width, source.height, kOpacityMicromapMaxLevel, kOpacityMicromapTargetEdge);

    Vector<u32> offsets(ommCount);
    size_t dataSizeBeforeCompaction = 0;
    for (size_t i = 0; i < ommCount; ++i)
    {
        ScenePackerRequire(dataSizeBeforeCompaction <= UINT32_MAX, "Primitive OMM data exceeds pack format limits");
        offsets[i] = static_cast<u32>(dataSizeBeforeCompaction);
        dataSizeBeforeCompaction += meshopt_opacityMapEntrySize(levels[i], kOpacityMicromapStates);
    }
    ScenePackerRequire(dataSizeBeforeCompaction <= UINT32_MAX, "Primitive OMM data exceeds pack format limits");

    Vector<u8> data(dataSizeBeforeCompaction);
    const u8* const alphaChannel = source.pixels.data() + 3;
    for (size_t i = 0; i < ommCount; ++i)
    {
        const u32 tri = sources[i];
        ScenePackerRequire(tri < triangleCount, "OMM source triangle index is out of range");
        const f32* uv0 = reinterpret_cast<const f32*>(&ommUvs[outIndices[tri * 3 + 0]]);
        const f32* uv1 = reinterpret_cast<const f32*>(&ommUvs[outIndices[tri * 3 + 1]]);
        const f32* uv2 = reinterpret_cast<const f32*>(&ommUvs[outIndices[tri * 3 + 2]]);
        meshopt_opacityMapRasterize(data.data() + offsets[i], levels[i], kOpacityMicromapStates, uv0, uv1, uv2, alphaChannel, 4, source.rowPitch, source.width, source.height);
    }

    size_t compactedCount = meshopt_opacityMapCompact(data.data(), data.size(), levels.data(), offsets.data(), ommCount, ommIndices.data(), triangleCount, kOpacityMicromapStates);
    const size_t dataSizeAfterCompaction =
        (compactedCount == 0) ? 0 : static_cast<size_t>(offsets[compactedCount - 1]) + meshopt_opacityMapEntrySize(levels[compactedCount - 1], kOpacityMicromapStates);
    ScenePackerRequire(compactedCount <= UINT32_MAX, "Primitive OMM entry count exceeds pack format limits");
    ScenePackerRequire(dataSizeAfterCompaction <= UINT32_MAX, "Primitive compacted OMM data exceeds pack format limits");
    for (i32 ommIndex : ommIndices)
    {
        ScenePackerRequire(ommIndex >= -kOpacityMicromapStates, "Primitive OMM special index is out of range");
        ScenePackerRequire(ommIndex < static_cast<i32>(compactedCount), "Primitive OMM index is out of range");
    }

    outPrim.ommIndexOffset = static_cast<u32>(outData.indices.size());
    outPrim.ommIndexCount = static_cast<u32>(triangleCount);
    outPrim.ommDescOffset = static_cast<u32>(outData.descs.size());
    outPrim.ommDescCount = static_cast<u32>(compactedCount);
    outPrim.ommDataByteOffset = outData.data.size();
    outPrim.ommDataByteSize = static_cast<u32>(dataSizeAfterCompaction);
    outPrim.ommFormat = kOpacityMicromapStates;

    for (i32 ommIndex : ommIndices)
    {
        outData.indices.push_back(static_cast<i32>(ommIndex));
    }

    for (size_t i = 0; i < compactedCount; ++i)
    {
        const size_t entrySize = meshopt_opacityMapEntrySize(levels[i], kOpacityMicromapStates);
        ScenePackerRequire(offsets[i] <= UINT32_MAX && entrySize <= UINT32_MAX, "Primitive OMM entry exceeds pack format limits");
        OpacityMicromapDescRecord desc;
        desc.dataByteOffset = offsets[i];
        desc.dataByteSize = static_cast<u32>(entrySize);
        desc.subdivisionLevel = levels[i];
        desc.reserved = 0;
        outData.descs.push_back(desc);
    }
    outData.data.insert(outData.data.end(), data.begin(), data.begin() + dataSizeAfterCompaction);

    outData.maskedPrimitiveCount += 1;
    outData.entryCount += compactedCount;
    outData.dataBytesBeforeCompaction += dataSizeBeforeCompaction;
    outData.dataBytesAfterCompaction += dataSizeAfterCompaction;
}
