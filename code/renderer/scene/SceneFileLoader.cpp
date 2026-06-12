// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/SceneFileLoader.h"

#include "common/IskurPackFormat.h"
#include "shaders/CPUGPU.h"

struct MappedSceneFile
{
    ~MappedSceneFile()
    {
        if (data)
        {
            UnmapViewOfFile(data);
        }
        if (mapping)
        {
            CloseHandle(mapping);
        }
        if (file != INVALID_HANDLE_VALUE)
        {
            CloseHandle(file);
        }
    }

    HANDLE file = INVALID_HANDLE_VALUE;
    HANDLE mapping = nullptr;
    const u8* data = nullptr;
    u64 size = 0;
};

namespace
{
using namespace IEPack;

bool IsSubrangeValid(u64 offset, u64 size, u64 totalSize)
{
    return offset <= totalSize && size <= (totalSize - offset);
}

template <typename T> bool IsCountedRangeValid(u64 offset, u32 count, u64 totalSize)
{
    if (offset > totalSize)
    {
        return false;
    }
    const u64 remaining = totalSize - offset;
    return static_cast<u64>(count) <= (remaining / sizeof(T));
}

SharedPtr<MappedSceneFile> MapSceneFile(const std::filesystem::path& path)
{
    SharedPtr<MappedSceneFile> mappedFile = IE_MakeSharedPtr<MappedSceneFile>();
    mappedFile->file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    IE_Assert(mappedFile->file != INVALID_HANDLE_VALUE);

    LARGE_INTEGER fileSize;
    IE_Assert(GetFileSizeEx(mappedFile->file, &fileSize));
    IE_Assert(fileSize.QuadPart > 0);
    mappedFile->size = static_cast<u64>(fileSize.QuadPart);

    mappedFile->mapping = CreateFileMappingW(mappedFile->file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    IE_Assert(mappedFile->mapping != nullptr);

    mappedFile->data = static_cast<const u8*>(MapViewOfFile(mappedFile->mapping, FILE_MAP_READ, 0, 0, 0));
    IE_Assert(mappedFile->data != nullptr);
    return mappedFile;
}

void SetChunkView(const ChunkRecord* ch, u64 blobSize, u64& outOffset, u64& outSize)
{
    outOffset = 0;
    outSize = 0;
    if (!ch)
    {
        return;
    }
    IE_Assert(IsSubrangeValid(ch->offset, ch->size, blobSize));
    outOffset = ch->offset;
    outSize = ch->size;
}

template <typename T> void CopyChunkArray(Vector<T>& dst, const ChunkRecord* ch, const u8* blob, u64 blobSize)
{
    if (!ch)
    {
        dst.clear();
        return;
    }

    IE_Assert(ch->size % sizeof(T) == 0);
    IE_Assert(IsSubrangeValid(ch->offset, ch->size, blobSize));

    const u32 count = static_cast<u32>(ch->size / sizeof(T));
    const auto* src = reinterpret_cast<const T*>(blob + ch->offset);

    dst.resize(count);
    if (count)
    {
        std::memcpy(dst.data(), src, static_cast<size_t>(count) * sizeof(T));
    }
}

} // namespace

SceneFileData LoadSceneFile(const std::filesystem::path& packFile)
{
    SceneFileData out{};
    out.mappedFile = MapSceneFile(packFile);
    out.fileData = out.mappedFile->data;
    out.fileSize = out.mappedFile->size;

    const u8* const blob = out.fileData;
    const u64 blobSize = out.fileSize;
    IE_Assert(blob && blobSize > 0);
    IE_Assert(blobSize >= sizeof(PackHeader));

    const auto* hdr = reinterpret_cast<const PackHeader*>(blob);
    IE_Assert(IEPack::HasPackMagic(hdr->magic));
    IE_Assert(hdr->version == PACK_VERSION_LATEST);
    IE_Assert(IsCountedRangeValid<ChunkRecord>(hdr->chunkTableOffset, hdr->chunkCount, blobSize));

    const auto* chunks = reinterpret_cast<const ChunkRecord*>(blob + hdr->chunkTableOffset);
    for (u32 i = 0; i < hdr->chunkCount; ++i)
    {
        IE_Assert(IsSubrangeValid(chunks[i].offset, chunks[i].size, blobSize));
    }

    auto findChunk = [&](u32 id) -> const ChunkRecord* {
        for (u32 i = 0; i < hdr->chunkCount; ++i)
        {
            if (chunks[i].id == id)
            {
                return &chunks[i];
            }
        }
        return nullptr;
    };

    const auto* cPRIM = findChunk(CH_PRIM);
    const auto* cVERT = findChunk(CH_VERT);
    const auto* cINDX = findChunk(CH_INDX);
    const auto* cMSHL = findChunk(CH_MSHL);
    const auto* cMLVT = findChunk(CH_MLVT);
    const auto* cMLTR = findChunk(CH_MLTR);
    const auto* cMLBD = findChunk(CH_MLBD);
    const auto* cOMIX = findChunk(CH_OMIX);
    const auto* cOMDS = findChunk(CH_OMDS);
    const auto* cOMDT = findChunk(CH_OMDT);
    const auto* cTXHD = findChunk(CH_TXHD);
    const auto* cTXSR = findChunk(CH_TXSR);
    const auto* cTXTB = findChunk(CH_TXTB);
    const auto* cSAMP = findChunk(CH_SAMP);
    const auto* cMATL = findChunk(CH_MATL);
    const auto* cINST = findChunk(CH_INST);

    IE_Assert(cPRIM && cVERT && cINDX && cMSHL && cMLVT && cMLTR && cMLBD && cOMIX && cOMDS && cOMDT);

    SetChunkView(cVERT, blobSize, out.vertBlobOffset, out.vertBlobSize);
    SetChunkView(cINDX, blobSize, out.idxBlobOffset, out.idxBlobSize);
    SetChunkView(cMSHL, blobSize, out.mshlBlobOffset, out.mshlBlobSize);
    SetChunkView(cMLVT, blobSize, out.mlvtBlobOffset, out.mlvtBlobSize);
    SetChunkView(cMLTR, blobSize, out.mltrBlobOffset, out.mltrBlobSize);
    SetChunkView(cMLBD, blobSize, out.mlbdBlobOffset, out.mlbdBlobSize);
    SetChunkView(cOMDT, blobSize, out.ommDataBlobOffset, out.ommDataBlobSize);

    IE_Assert(hdr->primCount <= (cPRIM->size / sizeof(PrimRecord)));
    {
        const auto* prim = reinterpret_cast<const PrimRecord*>(blob + cPRIM->offset);
        out.prims.assign(prim, prim + hdr->primCount);
    }

    CopyChunkArray<i32>(out.ommIndices, cOMIX, blob, blobSize);
    CopyChunkArray<OpacityMicromapDescRecord>(out.ommDescs, cOMDS, blob, blobSize);

    if (cTXHD && cTXTB)
    {
        IE_Assert(cTXSR);
        IE_Assert(cTXHD->size % sizeof(TextureRecord) == 0);
        const u32 txCount = static_cast<u32>(cTXHD->size / sizeof(TextureRecord));

        IE_Assert(cTXSR->size % sizeof(TextureSubresourceRecord) == 0);
        const u32 txSubresourceCount = static_cast<u32>(cTXSR->size / sizeof(TextureSubresourceRecord));

        IE_Assert(IsSubrangeValid(cTXTB->offset, cTXTB->size, blobSize));

        out.texTable.resize(txCount);
        const auto* txDisk = reinterpret_cast<const TextureRecord*>(blob + cTXHD->offset);
        const auto* txSubresourceDisk = reinterpret_cast<const TextureSubresourceRecord*>(blob + cTXSR->offset);
        out.texSubresources.assign(txSubresourceDisk, txSubresourceDisk + txSubresourceCount);

        if (txCount)
        {
            for (u32 i = 0; i < txCount; ++i)
            {
                IE_Assert(txDisk[i].byteOffset + txDisk[i].byteSize <= cTXTB->size);
                IE_Assert(txDisk[i].subresourceOffset <= txSubresourceCount);
                IE_Assert(txDisk[i].subresourceCount <= (txSubresourceCount - txDisk[i].subresourceOffset));
            }

            std::memcpy(out.texTable.data(), txDisk, static_cast<size_t>(txCount) * sizeof(TextureRecord));
        }

        SetChunkView(cTXTB, blobSize, out.texBlobOffset, out.texBlobSize);
    }

    CopyChunkArray<D3D12_SAMPLER_DESC>(out.samplers, cSAMP, blob, blobSize);
    CopyChunkArray<MaterialRecord>(out.materials, cMATL, blob, blobSize);

    if (cINST)
    {
        IE_Assert(cINST->size % sizeof(InstanceRecord) == 0);
        IE_Assert(cINST->offset + cINST->size <= blobSize);

        const u32 instCount = static_cast<u32>(cINST->size / sizeof(InstanceRecord));
        const auto* id = reinterpret_cast<const InstanceRecord*>(blob + cINST->offset);
        const u32 primCount = static_cast<u32>(out.prims.size());
        IE_Assert(primCount > 0);

        out.instances.assign(id, id + instCount);
    }

    for (const PrimRecord& prim : out.prims)
    {
        IE_Assert(prim.ommFormat == 0 || prim.ommFormat == 4);
        IE_Assert(static_cast<size_t>(prim.ommIndexOffset) + static_cast<size_t>(prim.ommIndexCount) <= out.ommIndices.size());
        IE_Assert(static_cast<size_t>(prim.ommDescOffset) + static_cast<size_t>(prim.ommDescCount) <= out.ommDescs.size());
        IE_Assert(prim.ommDataByteOffset + prim.ommDataByteSize <= out.ommDataBlobSize);

        for (u32 i = 0; i < prim.ommDescCount; ++i)
        {
            const auto& desc = out.ommDescs[prim.ommDescOffset + i];
            IE_Assert(desc.dataByteOffset + desc.dataByteSize <= prim.ommDataByteSize);
        }
    }

    return out;
}
