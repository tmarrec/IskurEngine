// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "tools/IskurScenePacker/ScenePackWriter.h"

#include "common/Asserts.h"
#include "common/IskurPackFormat.h"
#include "tools/IskurScenePacker/MeshPacker.h"
#include "tools/IskurScenePacker/SceneImageLoader.h"
#include "tools/IskurScenePacker/ScenePackerCommon.h"

#include <DirectXTex.h>
#include <algorithm>
#include <d3d12.h>
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <fstream>
#include <print>
#include <unordered_map>

using namespace DirectX;
using namespace IEPack;
namespace fs = std::filesystem;

namespace
{
enum : u32
{
    IMG_BASECOLOR = 1u << 0,
    IMG_NORMAL = 1u << 1,
    IMG_METALROUGH = 1u << 2,
    IMG_OCCLUSION = 1u << 3,
    IMG_EMISSIVE = 1u << 4
};

static Vector<u32> BuildImageUsageFlags(const fastgltf::Asset& asset)
{
    Vector<u32> flags(asset.images.size(), 0);
    auto mark = [&](const auto& opt, u32 f) {
        if (!opt)
        {
            return;
        }
        const size_t ti = opt->textureIndex;
        if (ti >= asset.textures.size())
        {
            return;
        }
        const auto& tex = asset.textures[ti];
        if (!tex.imageIndex)
        {
            return;
        }
        const size_t img = *tex.imageIndex;
        if (img >= flags.size())
        {
            return;
        }
        flags[img] |= f;
    };
    for (const auto& m : asset.materials)
    {
        mark(m.pbrData.baseColorTexture, IMG_BASECOLOR);
        mark(m.normalTexture, IMG_NORMAL);
        mark(m.pbrData.metallicRoughnessTexture, IMG_METALROUGH);
        mark(m.occlusionTexture, IMG_OCCLUSION);
        mark(m.emissiveTexture, IMG_EMISSIVE);
    }
    return flags;
}

static void BuildTexturesToMemory(const fs::path& glbPath, const fastgltf::Asset& asset, const Vector<u32>& imgUsage, bool fastCompress, Vector<TextureRecord>& outTable,
                                  Vector<TextureSubresourceRecord>& outSubresources, Vector<u8>& outBlob)
{
    const fs::path baseDir = glbPath.parent_path();
    Vector<u8> done(asset.images.size(), 0);

    for (size_t t = 0; t < asset.textures.size(); ++t)
    {
        const auto& tex = asset.textures[t];
        if (!tex.imageIndex)
        {
            continue;
        }

        const size_t imgIndex = *tex.imageIndex;
        if (imgIndex >= asset.images.size())
        {
            continue;
        }
        if (done[imgIndex])
        {
            continue;
        }
        const auto& img = asset.images[imgIndex];
        String srcDesc;
        std::visit(fastgltf::visitor{
                       [&](const fastgltf::sources::URI& uri) { srcDesc = String(uri.uri.string()); },
                       [&](const fastgltf::sources::BufferView& view) { srcDesc = String("bufferView#") + std::to_string(view.bufferViewIndex); },
                       [&](const fastgltf::sources::Array&) { srcDesc = "embedded"; },
                       [&](const fastgltf::sources::Vector&) { srcDesc = "embedded"; },
                       [&](const fastgltf::sources::ByteView&) { srcDesc = "embedded"; },
                       [&](auto&) { srcDesc = "unknown"; },
                   },
                   img.data);

        const u8* raw = nullptr;
        size_t rawSize = 0;
        Vector<u8> owned;

        bool okLoad = SceneImageLoader::LoadImageBytes(baseDir, asset, imgIndex, raw, rawSize, owned);
        if (!okLoad)
        {
            ScenePackerFatal("Failed to load image bytes from glTF");
        }

        std::println("[tex {}][img {}] src=\"{}\"", t, imgIndex, srcDesc);

        const u32 usage = (imgIndex < imgUsage.size()) ? imgUsage[imgIndex] : 0u;
        const bool isNormal = (usage & IMG_NORMAL) != 0;
        const bool isNonColor = isNormal || ((usage & (IMG_METALROUGH | IMG_OCCLUSION)) != 0);
        const bool isSRGB = !isNonColor && ((usage & (IMG_BASECOLOR | IMG_EMISSIVE)) != 0);
        if ((usage & (IMG_BASECOLOR | IMG_EMISSIVE)) && (usage & (IMG_NORMAL | IMG_METALROUGH | IMG_OCCLUSION)))
        {
            std::println("Warning: image {} used as both color and non-color; treating as non-color", imgIndex);
        }
        DXGI_FORMAT wantBase = isSRGB ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

        ScratchImage loaded;
        const WIC_FLAGS wicFlags = isNonColor ? WIC_FLAGS_IGNORE_SRGB : WIC_FLAGS_NONE;
        HRESULT hrDec = SceneImageLoader::LoadMemory(raw, rawSize, loaded, wicFlags);
        if (!IE_Try(hrDec))
        {
            ScenePackerFatal("Image decode failed");
        }

        const Image* srcImages = nullptr;
        size_t srcCount = 0;
        TexMetadata meta;
        ScratchImage converted;

        bool didConvert = loaded.GetMetadata().format != wantBase;
        if (didConvert)
        {
            HRESULT hrC = Convert(loaded.GetImages(), loaded.GetImageCount(), loaded.GetMetadata(), wantBase, TEX_FILTER_DEFAULT, 0.0f, converted);
            if (!IE_Try(hrC))
            {
                ScenePackerFatal("Image format conversion failed");
            }
            srcImages = converted.GetImages();
            srcCount = converted.GetImageCount();
            meta = converted.GetMetadata();
        }
        else
        {
            srcImages = loaded.GetImages();
            srcCount = loaded.GetImageCount();
            meta = loaded.GetMetadata();
        }

        ScratchImage mip;
        TEX_FILTER_FLAGS mipFilter = TEX_FILTER_LINEAR;
        if (isSRGB)
        {
            mipFilter = static_cast<TEX_FILTER_FLAGS>(mipFilter | TEX_FILTER_SRGB);
        }
        if (isNonColor)
        {
            mipFilter = static_cast<TEX_FILTER_FLAGS>(mipFilter | TEX_FILTER_FORCE_NON_WIC);
        }

        if (SUCCEEDED(GenerateMipMaps(srcImages, srcCount, meta, mipFilter, 0, mip)))
        {
            srcImages = mip.GetImages();
            srcCount = mip.GetImageCount();
            meta = mip.GetMetadata();
        }

        DXGI_FORMAT compFmt = isNormal ? DXGI_FORMAT_BC5_UNORM : (isSRGB ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM);
        TEX_COMPRESS_FLAGS comp = TEX_COMPRESS_PARALLEL;
        if (!isNormal && fastCompress)
        {
            comp |= TEX_COMPRESS_BC7_QUICK;
        }

        ScratchImage bc;
        HRESULT hrComp = Compress(srcImages, srcCount, meta, compFmt, comp, 0.5f, bc);
        if (!IE_Try(hrComp) && (comp & TEX_COMPRESS_BC7_QUICK))
        {
            TEX_COMPRESS_FLAGS retryComp = static_cast<TEX_COMPRESS_FLAGS>(comp & ~TEX_COMPRESS_BC7_QUICK);
            hrComp = Compress(srcImages, srcCount, meta, compFmt, retryComp, 0.5f, bc);
        }

        if (!IE_Try(hrComp))
        {
            ScenePackerFatal("BC compression failed");
        }

        const TexMetadata& bcMeta = bc.GetMetadata();
        const Image* bcImages = bc.GetImages();
        const size_t bcImageCount = bc.GetImageCount();
        ScenePackerRequire(bcImages != nullptr && bcImageCount > 0, "Compressed texture has no subresources");
        ScenePackerRequire(bcImageCount <= UINT32_MAX, "Texture subresource count exceeds pack format limits");
        ScenePackerRequire(outSubresources.size() <= UINT32_MAX, "Texture subresource table exceeds pack format limits");

        TextureRecord tr;
        tr.imageIndex = static_cast<u32>(imgIndex);
        tr.format = static_cast<u32>(bcMeta.format);
        tr.dimension = static_cast<u32>(bcMeta.dimension);
        tr.miscFlags = static_cast<u32>(bcMeta.miscFlags);
        tr.miscFlags2 = static_cast<u32>(bcMeta.miscFlags2);
        tr.width = static_cast<u32>(bcMeta.width);
        tr.height = static_cast<u32>(bcMeta.height);
        tr.depth = static_cast<u32>(bcMeta.depth);
        tr.arraySize = static_cast<u32>(bcMeta.arraySize);
        tr.mipLevels = static_cast<u32>(bcMeta.mipLevels);
        tr.subresourceOffset = static_cast<u32>(outSubresources.size());
        tr.subresourceCount = static_cast<u32>(bcImageCount);
        tr.byteOffset = static_cast<u64>(outBlob.size());

        for (size_t i = 0; i < bcImageCount; ++i)
        {
            const Image& image = bcImages[i];
            ScenePackerRequire(image.rowPitch <= UINT32_MAX, "Texture row pitch exceeds pack format limits");
            ScenePackerRequire(image.slicePitch <= UINT32_MAX, "Texture slice pitch exceeds pack format limits");
            TextureSubresourceRecord subresource;
            subresource.byteOffset = static_cast<u64>(outBlob.size()) - tr.byteOffset;
            subresource.byteSize = static_cast<u64>(image.slicePitch);
            subresource.rowPitch = static_cast<u32>(image.rowPitch);
            subresource.slicePitch = static_cast<u32>(image.slicePitch);
            outSubresources.push_back(subresource);
            outBlob.insert(outBlob.end(), image.pixels, image.pixels + image.slicePitch);
        }

        tr.byteSize = static_cast<u64>(outBlob.size()) - tr.byteOffset;
        outTable.push_back(tr);
        done[imgIndex] = 1;
    }
}

static D3D12_TEXTURE_ADDRESS_MODE MapWrapModeGLTFToD3D12Addr(fastgltf::Wrap wrap)
{
    switch (wrap)
    {
    case fastgltf::Wrap::MirroredRepeat:
        return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    case fastgltf::Wrap::ClampToEdge:
        return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    default:
        return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    }
}

struct FilterInfo
{
    D3D12_FILTER filter;
    UINT maxAnisotropy;
};

static FilterInfo BakeD3D12Filter(fastgltf::Optional<fastgltf::Filter> minFilter, fastgltf::Optional<fastgltf::Filter> magFilter)
{
    constexpr UINT kMaterialMaxAnisotropy = 16;
    const fastgltf::Filter minF = minFilter ? *minFilter : fastgltf::Filter::LinearMipMapLinear;
    const fastgltf::Filter magF = magFilter ? *magFilter : fastgltf::Filter::Linear;

    if (minF == fastgltf::Filter::NearestMipMapNearest && magF == fastgltf::Filter::Nearest)
    {
        return {D3D12_FILTER_MIN_MAG_MIP_POINT, 1};
    }

    return {D3D12_FILTER_ANISOTROPIC, kMaterialMaxAnisotropy};
}

static D3D12_SAMPLER_DESC MakeDefaultSamplerDesc()
{
    D3D12_SAMPLER_DESC samplerDesc;
    FilterInfo fi = BakeD3D12Filter(fastgltf::Filter::LinearMipMapLinear, fastgltf::Filter::Linear);
    samplerDesc.Filter = fi.filter;
    samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplerDesc.MipLODBias = 0.0f;
    samplerDesc.MinLOD = 0.0f;
    samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
    samplerDesc.MaxAnisotropy = fi.maxAnisotropy;
    samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    samplerDesc.BorderColor[0] = 0.0f;
    samplerDesc.BorderColor[1] = 0.0f;
    samplerDesc.BorderColor[2] = 0.0f;
    samplerDesc.BorderColor[3] = 0.0f;
    return samplerDesc;
}

static bool HasMissingSampler(const fastgltf::Asset& asset)
{
    for (const auto& t : asset.textures)
    {
        if (!t.samplerIndex || *t.samplerIndex >= asset.samplers.size())
        {
            return true;
        }
    }
    return false;
}

static u32 BuildSamplerTable(const fastgltf::Asset& asset, Vector<D3D12_SAMPLER_DESC>& outSamp)
{
    for (const fastgltf::Sampler& s : asset.samplers)
    {
        D3D12_SAMPLER_DESC samplerDesc;
        FilterInfo fi = BakeD3D12Filter(s.minFilter, s.magFilter);
        samplerDesc.Filter = fi.filter;
        samplerDesc.AddressU = MapWrapModeGLTFToD3D12Addr(s.wrapS);
        samplerDesc.AddressV = MapWrapModeGLTFToD3D12Addr(s.wrapT);
        samplerDesc.AddressW = samplerDesc.AddressV;
        samplerDesc.MipLODBias = 0.0f;
        samplerDesc.MinLOD = 0.0f;
        samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
        samplerDesc.MaxAnisotropy = fi.maxAnisotropy;
        samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        samplerDesc.BorderColor[0] = 0.0f;
        samplerDesc.BorderColor[1] = 0.0f;
        samplerDesc.BorderColor[2] = 0.0f;
        samplerDesc.BorderColor[3] = 0.0f;
        outSamp.push_back(samplerDesc);
    }

    u32 defaultSamplerIndex = UINT32_MAX;
    if (outSamp.empty() || HasMissingSampler(asset))
    {
        defaultSamplerIndex = static_cast<u32>(outSamp.size());
        outSamp.push_back(MakeDefaultSamplerDesc());
    }
    return defaultSamplerIndex;
}

static void BuildMaterialTable(const fastgltf::Asset& asset, const Vector<TextureRecord>& texTable, Vector<MaterialRecord>& outMatl, u32 defaultSamplerIndex)
{
    std::unordered_map<i32, i32> texToTxhd;
    texToTxhd.reserve(texTable.size());
    for (size_t i = 0; i < texTable.size(); ++i)
    {
        texToTxhd[static_cast<i32>(texTable[i].imageIndex)] = static_cast<i32>(i);
    }

    auto texIndexToTxhd = [&](size_t texIndex) -> i32 {
        if (texIndex >= asset.textures.size())
        {
            return -1;
        }
        const auto& tex = asset.textures[texIndex];
        if (!tex.imageIndex)
        {
            return -1;
        }
        i32 img = static_cast<i32>(*tex.imageIndex);
        auto it = texToTxhd.find(img);
        return (it == texToTxhd.end()) ? -1 : it->second;
    };

    auto parseAlphaMode = [](const fastgltf::Material& m) -> u32 {
        if (m.alphaMode == fastgltf::AlphaMode::Mask)
        {
            return MATF_ALPHA_MASK;
        }
        if (m.alphaMode == fastgltf::AlphaMode::Blend)
        {
            return MATF_ALPHA_BLEND;
        }
        return 0;
    };

    const size_t matCount = std::max<size_t>(1, asset.materials.size());
    outMatl.assign(matCount, MaterialRecord{});

    for (size_t i = 0; i < matCount; ++i)
    {
        MaterialRecord mr;
        mr.baseColorTx = mr.normalTx = mr.metallicRoughTx = mr.occlusionTx = mr.emissiveTx = -1;
        mr.baseColorSampler = mr.normalSampler = mr.metallicRoughSampler = mr.occlusionSampler = mr.emissiveSampler = UINT32_MAX;
        mr.baseColorFactor[0] = mr.baseColorFactor[1] = mr.baseColorFactor[2] = mr.baseColorFactor[3] = 1.0f;
        mr.emissiveFactor[0] = mr.emissiveFactor[1] = mr.emissiveFactor[2] = 0.0f;
        mr.metallicFactor = 1.0f;
        mr.roughnessFactor = 1.0f;
        mr.normalScale = 1.0f;
        mr.occlusionStrength = 1.0f;
        mr.alphaCutoff = 0.5f;
        mr.flags = 0;

        if (!asset.materials.empty())
        {
            const fastgltf::Material& m = asset.materials[i];

            mr.baseColorFactor[0] = static_cast<f32>(m.pbrData.baseColorFactor.x());
            mr.baseColorFactor[1] = static_cast<f32>(m.pbrData.baseColorFactor.y());
            mr.baseColorFactor[2] = static_cast<f32>(m.pbrData.baseColorFactor.z());
            mr.baseColorFactor[3] = static_cast<f32>(m.pbrData.baseColorFactor.w());

            mr.metallicFactor = static_cast<f32>(m.pbrData.metallicFactor);
            mr.roughnessFactor = static_cast<f32>(m.pbrData.roughnessFactor);

            mr.emissiveFactor[0] = static_cast<f32>(m.emissiveFactor.x());
            mr.emissiveFactor[1] = static_cast<f32>(m.emissiveFactor.y());
            mr.emissiveFactor[2] = static_cast<f32>(m.emissiveFactor.z());

            if (m.alphaMode == fastgltf::AlphaMode::Mask)
            {
                mr.alphaCutoff = static_cast<f32>(m.alphaCutoff);
            }

            mr.flags |= parseAlphaMode(m);
            if (m.doubleSided)
            {
                mr.flags |= MATF_DOUBLE_SIDED;
            }

            ScenePackerRequire(IsFiniteF32(mr.baseColorFactor[0]) && IsFiniteF32(mr.baseColorFactor[1]) && IsFiniteF32(mr.baseColorFactor[2]) && IsFiniteF32(mr.baseColorFactor[3]),
                               "Material baseColorFactor contains NaN/Inf");
            ScenePackerRequire(IsFiniteF32(mr.metallicFactor) && IsFiniteF32(mr.roughnessFactor) && IsFiniteF32(mr.normalScale) && IsFiniteF32(mr.occlusionStrength) && IsFiniteF32(mr.alphaCutoff),
                               "Material scalar parameter contains NaN/Inf");
            ScenePackerRequire(IsFiniteF32(mr.emissiveFactor[0]) && IsFiniteF32(mr.emissiveFactor[1]) && IsFiniteF32(mr.emissiveFactor[2]), "Material emissiveFactor contains NaN/Inf");

            auto chooseSampler = [&](size_t texIndex) -> u32 {
                if (texIndex >= asset.textures.size())
                {
                    return UINT32_MAX;
                }
                const auto& tex = asset.textures[texIndex];
                if (!tex.samplerIndex)
                {
                    return defaultSamplerIndex;
                }
                if (*tex.samplerIndex >= asset.samplers.size())
                {
                    return defaultSamplerIndex;
                }
                return static_cast<u32>(*tex.samplerIndex);
            };

            if (m.pbrData.baseColorTexture)
            {
                const size_t ti = m.pbrData.baseColorTexture->textureIndex;
                mr.baseColorTx = texIndexToTxhd(ti);
                if (mr.baseColorTx >= 0)
                {
                    mr.baseColorSampler = chooseSampler(ti);
                }
            }

            if (m.normalTexture)
            {
                const size_t ti = m.normalTexture->textureIndex;
                mr.normalTx = texIndexToTxhd(ti);
                mr.normalScale = static_cast<f32>(m.normalTexture->scale);
                if (mr.normalTx >= 0)
                {
                    mr.normalSampler = chooseSampler(ti);
                }
            }

            if (m.pbrData.metallicRoughnessTexture)
            {
                const size_t ti = m.pbrData.metallicRoughnessTexture->textureIndex;
                mr.metallicRoughTx = texIndexToTxhd(ti);
                if (mr.metallicRoughTx >= 0)
                {
                    mr.metallicRoughSampler = chooseSampler(ti);
                }
            }

            if (m.occlusionTexture)
            {
                const size_t ti = m.occlusionTexture->textureIndex;
                mr.occlusionTx = texIndexToTxhd(ti);
                mr.occlusionStrength = static_cast<f32>(m.occlusionTexture->strength);
                if (mr.occlusionTx >= 0)
                {
                    mr.occlusionSampler = chooseSampler(ti);
                }
            }

            if (m.emissiveTexture)
            {
                const size_t ti = m.emissiveTexture->textureIndex;
                mr.emissiveTx = texIndexToTxhd(ti);
                if (mr.emissiveTx >= 0)
                {
                    mr.emissiveSampler = chooseSampler(ti);
                }
            }
        }

        outMatl[i] = mr;
    }
}

static void ResolveInstanceMaterials(const Vector<PrimRecord>& prims, const Vector<MaterialRecord>& mats, Vector<InstanceRecord>& inst)
{
    const u32 matCount = static_cast<u32>(mats.empty() ? 1 : mats.size());

    for (auto& I : inst)
    {
        u32 mat = (I.primIndex < prims.size()) ? prims[I.primIndex].materialIndex : 0u;
        if (mat >= matCount)
        {
            mat = 0u;
        }
        I.materialIndex = mat;
    }
}

static void ProcessAllMeshesAndWritePack(const fs::path& outPackPath, const fs::path& glbPath, const fastgltf::Asset& asset, bool fastCompress)
{
    MeshPackData meshData = BuildMeshPackData(glbPath, asset);
    const Vector<PrimRecord>& prims = meshData.primitives;
    const Vector<Vertex>& blobVertices = meshData.vertices;
    const Vector<u32>& blobIndices = meshData.indices;
    const Vector<IskurMeshlet>& blobMeshlets = meshData.meshlets;
    const Vector<u32>& blobMLVerts = meshData.meshletVertices;
    const Vector<u8>& blobMLTris = meshData.meshletTriangles;
    const Vector<MeshletBounds>& blobMLBounds = meshData.meshletBounds;
    const Vector<i32>& blobOmmIndices = meshData.opacityMicromaps.indices;
    const Vector<OpacityMicromapDescRecord>& blobOmmDescs = meshData.opacityMicromaps.descs;
    const Vector<u8>& blobOmmData = meshData.opacityMicromaps.data;
    const OpacityMicromapPackData& ommStats = meshData.opacityMicromaps;
    Vector<InstanceRecord>& instTable = meshData.instances;

    Vector<TextureRecord> texTable;
    Vector<TextureSubresourceRecord> texSubresources;
    Vector<u8> texBlob;
    {
        auto imgUsage = BuildImageUsageFlags(asset);
        BuildTexturesToMemory(glbPath, asset, imgUsage, fastCompress, texTable, texSubresources, texBlob);
        if (!asset.textures.empty() && texTable.empty())
        {
            ScenePackerFatal("Texture table is empty despite glTF having textures");
        }
    }

    Vector<D3D12_SAMPLER_DESC> sampTable;
    Vector<MaterialRecord> matTable;
    const u32 defaultSamplerIndex = BuildSamplerTable(asset, sampTable);
    BuildMaterialTable(asset, texTable, matTable, defaultSamplerIndex);

    if (!instTable.empty())
    {
        ResolveInstanceMaterials(prims, matTable, instTable);
    }

    Vector<ChunkRecord> chunks;
    u32 chunkCount = 10u + (texTable.empty() ? 0u : 3u) + (sampTable.empty() ? 0u : 1u) + (matTable.empty() ? 0u : 1u) + (instTable.empty() ? 0u : 1u);

    const u64 ofsHeader = 0;
    const u64 ofsChunkTbl = ofsHeader + sizeof(PackHeader);
    const u64 ofsPrimTbl = ofsChunkTbl + chunkCount * sizeof(ChunkRecord);
    const u64 ofsVertices = ofsPrimTbl + prims.size() * sizeof(PrimRecord);
    const u64 ofsIndices = ofsVertices + blobVertices.size() * sizeof(Vertex);
    const u64 ofsMeshlets = ofsIndices + blobIndices.size() * sizeof(u32);
    const u64 ofsMLVerts = ofsMeshlets + blobMeshlets.size() * sizeof(IskurMeshlet);
    const u64 ofsMLTris = ofsMLVerts + blobMLVerts.size() * sizeof(u32);
    const u64 ofsMLBounds = ofsMLTris + blobMLTris.size();
    const u64 ofsOmmIndices = ofsMLBounds + blobMLBounds.size() * sizeof(MeshletBounds);
    const u64 ofsOmmDescs = ofsOmmIndices + blobOmmIndices.size() * sizeof(i32);
    const u64 ofsOmmData = ofsOmmDescs + blobOmmDescs.size() * sizeof(OpacityMicromapDescRecord);
    u64 cur = ofsOmmData + blobOmmData.size();

    const u64 ofsTxHd = texTable.empty() ? 0 : cur;
    if (!texTable.empty())
    {
        cur += texTable.size() * sizeof(TextureRecord);
    }
    const u64 ofsTxSr = texTable.empty() ? 0 : cur;
    if (!texTable.empty())
    {
        cur += texSubresources.size() * sizeof(TextureSubresourceRecord);
    }
    const u64 ofsTxTb = texTable.empty() ? 0 : cur;
    if (!texTable.empty())
    {
        cur += texBlob.size();
    }
    const u64 ofsSamp = sampTable.empty() ? 0 : cur;
    if (!sampTable.empty())
    {
        cur += sampTable.size() * sizeof(D3D12_SAMPLER_DESC);
    }
    const u64 ofsMatl = matTable.empty() ? 0 : cur;
    if (!matTable.empty())
    {
        cur += matTable.size() * sizeof(MaterialRecord);
    }
    const u64 ofsInst = instTable.empty() ? 0 : cur;
    if (!instTable.empty())
    {
        cur += instTable.size() * sizeof(InstanceRecord);
    }

    auto addChunk = [&](u32 id, u64 off, u64 size) {
        ChunkRecord r;
        r.id = id;
        r.offset = off;
        r.size = size;
        chunks.push_back(r);
    };

    addChunk(CH_PRIM, ofsPrimTbl, prims.size() * sizeof(PrimRecord));
    addChunk(CH_VERT, ofsVertices, blobVertices.size() * sizeof(Vertex));
    addChunk(CH_INDX, ofsIndices, blobIndices.size() * sizeof(u32));
    addChunk(CH_MSHL, ofsMeshlets, blobMeshlets.size() * sizeof(IskurMeshlet));
    addChunk(CH_MLVT, ofsMLVerts, blobMLVerts.size() * sizeof(u32));
    addChunk(CH_MLTR, ofsMLTris, blobMLTris.size());
    addChunk(CH_MLBD, ofsMLBounds, blobMLBounds.size() * sizeof(MeshletBounds));
    addChunk(CH_OMIX, ofsOmmIndices, blobOmmIndices.size() * sizeof(i32));
    addChunk(CH_OMDS, ofsOmmDescs, blobOmmDescs.size() * sizeof(OpacityMicromapDescRecord));
    addChunk(CH_OMDT, ofsOmmData, blobOmmData.size());

    if (!texTable.empty())
    {
        addChunk(CH_TXHD, ofsTxHd, texTable.size() * sizeof(TextureRecord));
        addChunk(CH_TXSR, ofsTxSr, texSubresources.size() * sizeof(TextureSubresourceRecord));
        addChunk(CH_TXTB, ofsTxTb, texBlob.size());
    }
    if (!sampTable.empty())
    {
        addChunk(CH_SAMP, ofsSamp, sampTable.size() * sizeof(D3D12_SAMPLER_DESC));
    }
    if (!matTable.empty())
    {
        addChunk(CH_MATL, ofsMatl, matTable.size() * sizeof(MaterialRecord));
    }
    if (!instTable.empty())
    {
        addChunk(CH_INST, ofsInst, instTable.size() * sizeof(InstanceRecord));
    }

    PackHeader hdr;
    std::memcpy(hdr.magic, PACK_MAGIC, sizeof(PACK_MAGIC));
    hdr.version = PACK_VERSION_LATEST;
    hdr.primCount = static_cast<u32>(prims.size());
    hdr.chunkCount = static_cast<u32>(chunks.size());
    hdr.reserved0 = 0;
    hdr.chunkTableOffset = ofsChunkTbl;

    std::ofstream out(outPackPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        ScenePackerFatal("Failed to open output pack file");
    }

    out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
    out.write(reinterpret_cast<const char*>(chunks.data()), static_cast<std::streamsize>(chunks.size() * sizeof(ChunkRecord)));
    out.write(reinterpret_cast<const char*>(prims.data()), static_cast<std::streamsize>(prims.size() * sizeof(PrimRecord)));
    out.write(reinterpret_cast<const char*>(blobVertices.data()), static_cast<std::streamsize>(blobVertices.size() * sizeof(Vertex)));
    out.write(reinterpret_cast<const char*>(blobIndices.data()), static_cast<std::streamsize>(blobIndices.size() * sizeof(u32)));
    out.write(reinterpret_cast<const char*>(blobMeshlets.data()), static_cast<std::streamsize>(blobMeshlets.size() * sizeof(IskurMeshlet)));
    out.write(reinterpret_cast<const char*>(blobMLVerts.data()), static_cast<std::streamsize>(blobMLVerts.size() * sizeof(u32)));
    out.write(reinterpret_cast<const char*>(blobMLTris.data()), static_cast<std::streamsize>(blobMLTris.size()));
    out.write(reinterpret_cast<const char*>(blobMLBounds.data()), static_cast<std::streamsize>(blobMLBounds.size() * sizeof(MeshletBounds)));
    out.write(reinterpret_cast<const char*>(blobOmmIndices.data()), static_cast<std::streamsize>(blobOmmIndices.size() * sizeof(i32)));
    out.write(reinterpret_cast<const char*>(blobOmmDescs.data()), static_cast<std::streamsize>(blobOmmDescs.size() * sizeof(OpacityMicromapDescRecord)));
    out.write(reinterpret_cast<const char*>(blobOmmData.data()), static_cast<std::streamsize>(blobOmmData.size()));
    if (!texTable.empty())
    {
        out.write(reinterpret_cast<const char*>(texTable.data()), static_cast<std::streamsize>(texTable.size() * sizeof(TextureRecord)));
        out.write(reinterpret_cast<const char*>(texSubresources.data()), static_cast<std::streamsize>(texSubresources.size() * sizeof(TextureSubresourceRecord)));
        out.write(reinterpret_cast<const char*>(texBlob.data()), static_cast<std::streamsize>(texBlob.size()));
    }
    if (!sampTable.empty())
    {
        out.write(reinterpret_cast<const char*>(sampTable.data()), static_cast<std::streamsize>(sampTable.size() * sizeof(D3D12_SAMPLER_DESC)));
    }
    if (!matTable.empty())
    {
        out.write(reinterpret_cast<const char*>(matTable.data()), static_cast<std::streamsize>(matTable.size() * sizeof(MaterialRecord)));
    }
    if (!instTable.empty())
    {
        out.write(reinterpret_cast<const char*>(instTable.data()), static_cast<std::streamsize>(instTable.size() * sizeof(InstanceRecord)));
    }

    if (!out.good())
    {
        ScenePackerFatal("Error writing pack file");
    }

    std::println("Meshes pack written: {}", outPackPath.string());
    std::println("  prims={}, verts={}, inds={}, meshlets={}, mlVerts={}, mlTris={} bytes, mlBounds={}", static_cast<size_t>(hdr.primCount), blobVertices.size(), blobIndices.size(),
                 blobMeshlets.size(), blobMLVerts.size(), blobMLTris.size(), blobMLBounds.size());
    std::println("  omm: maskedPrims={}, indices={}, entries={}, bytes(before={} after={})", ommStats.maskedPrimitiveCount, blobOmmIndices.size(), ommStats.entryCount,
                 ommStats.dataBytesBeforeCompaction, ommStats.dataBytesAfterCompaction);
    if (!texTable.empty())
    {
        std::println("  textures: {}", texTable.size());
    }
    if (!sampTable.empty())
    {
        std::println("  samplers: {}", sampTable.size());
    }
    if (!matTable.empty())
    {
        std::println("  materials: {}", matTable.size());
    }
    if (!instTable.empty())
    {
        std::println("  instances: {}", instTable.size());
    }
}

} // namespace

void WriteIskurScene(const fs::path& inGlb, const fs::path& outPack, bool fastCompress)
{
    constexpr auto supportedExtensions = fastgltf::Extensions::None;
    constexpr auto gltfOptions = fastgltf::Options::DontRequireValidAssetMember | fastgltf::Options::AllowDouble | fastgltf::Options::LoadExternalBuffers | fastgltf::Options::LoadExternalImages;

    fastgltf::Parser parser(supportedExtensions);
    fastgltf::Asset model{};

    auto loadAsset = [&](fastgltf::GltfDataGetter& input) {
        auto asset = parser.loadGltf(input, inGlb.parent_path(), gltfOptions);
        if (asset.error() != fastgltf::Error::None)
        {
            std::println("fastgltf load error for '{}': {} ({})", inGlb.string(), fastgltf::getErrorName(asset.error()), fastgltf::getErrorMessage(asset.error()));
            ScenePackerFatal("Failed to load GLB with fastgltf");
        }
        model = std::move(asset.get());
    };

    auto gltfFile = fastgltf::MappedGltfFile::FromPath(inGlb);
    if (gltfFile)
    {
        loadAsset(gltfFile.get());
    }
    else
    {
        std::println("fastgltf mapped file open failed for '{}': {} ({})", inGlb.string(), fastgltf::getErrorName(gltfFile.error()), fastgltf::getErrorMessage(gltfFile.error()));
        fastgltf::GltfFileStream gltfStream(inGlb);
        if (!gltfStream.isOpen())
        {
            ScenePackerFatal("Failed to open GLB file");
        }
        loadAsset(gltfStream);
    }

    std::println("Loaded GLB: {}", inGlb.string());
    ProcessAllMeshesAndWritePack(outPack, inGlb, model, fastCompress);
}
