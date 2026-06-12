// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/SceneResources.h"

#include <DirectXTex.h>

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/scene/SceneLoader.h"

#include <atomic>
#include <chrono>
#include <thread>

SceneResources::SceneResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps) : m_RenderDevice(renderDevice), m_BindlessHeaps(bindlessHeaps)
{
}

void SceneResources::Reset()
{
    m_DefaultWrapSamplerIdx = UINT_MAX;
    m_LinearSamplerIdx = UINT_MAX;

    m_TxhdToSrv.clear();
    m_SampToHeap.clear();
    m_Textures.clear();
    m_Materials.clear();
    m_Primitives.clear();
    m_MaterialsBuffer.reset();
    m_VerticesBuffer.reset();
    m_IndicesBuffer.reset();
    m_MeshletsBuffer.reset();
    m_MeshletVerticesBuffer.reset();
    m_MeshletTrianglesBuffer.reset();
    m_MeshletBoundsBuffer.reset();
    m_Instances.clear();
    m_InstancesDirty = true;
}

void SceneResources::ImportScene(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd)
{
    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] SceneResources {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    ImportSceneTextures(scene, cmd);
    logStep("import textures");

    ImportSceneSamplers(scene);
    logStep("import samplers");

    CreateDefaultSamplers();
    logStep("create default samplers");

    ImportSceneMaterials(scene, cmd);
    logStep("import materials");

    ImportScenePrimitives(scene, cmd);
    logStep("import primitives");

    ImportSceneInstances(scene);
    logStep("import instances");

    IE_LogInfo("[Scene Timing] SceneResources import total: {:.3f} ms", std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

const SharedPtr<Buffer>& SceneResources::GetMaterialsBuffer() const
{
    return m_MaterialsBuffer;
}

const Vector<Material>& SceneResources::GetMaterials() const
{
    return m_Materials;
}

const Vector<Primitive>& SceneResources::GetPrimitives() const
{
    return m_Primitives;
}

Vector<Primitive>& SceneResources::GetPrimitives()
{
    return m_Primitives;
}

const Vector<InstanceData>& SceneResources::GetInstances() const
{
    return m_Instances;
}

Vector<InstanceData>& SceneResources::GetInstances()
{
    return m_Instances;
}

Vector<RTInstance> SceneResources::BuildRTInstances() const
{
    Vector<RTInstance> rtInstances;
    rtInstances.reserve(m_Instances.size());

    for (const InstanceData& instance : m_Instances)
    {
        RTInstance rtInstance;
        rtInstance.primIndex = instance.primIndex;
        rtInstance.world = instance.world;
        rtInstances.push_back(rtInstance);
    }

    return rtInstances;
}

u32 SceneResources::GetLinearSamplerIdx() const
{
    return m_LinearSamplerIdx;
}

bool SceneResources::AreInstancesDirty() const
{
    return m_InstancesDirty;
}

void SceneResources::MarkInstancesDirty()
{
    m_InstancesDirty = true;
}

void SceneResources::ClearInstancesDirty()
{
    m_InstancesDirty = false;
}

void SceneResources::ImportSceneTextures(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd)
{
    using namespace DirectX;

    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] Textures {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    m_Textures.clear();
    m_TxhdToSrv.clear();
    m_Textures.reserve(scene.textures.size());
    m_TxhdToSrv.reserve(scene.textures.size());

    struct TextureUploadInfo
    {
        D3D12_RESOURCE_DESC resourceDesc;
        Vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts;
        Vector<UINT> rowCounts;
        Vector<UINT64> rowSizes;
    };

    const ComPtr<ID3D12Device14>& device = m_RenderDevice.GetDevice();
    const ComPtr<D3D12MA::Allocator>& allocator = m_RenderDevice.GetAllocator();
    Vector<TextureUploadInfo> uploadInfos(scene.textures.size());
    u64 uploadSize = 0;
    for (u32 textureIndex = 0; textureIndex < scene.textures.size(); ++textureIndex)
    {
        const LoadedTexture& src = scene.textures[textureIndex];
        IE_Assert(src.texelBytes != nullptr && src.texelByteCount > 0);
        IE_Assert(src.subresources != nullptr && src.subresourceCount > 0);

        TextureUploadInfo& info = uploadInfos[textureIndex];
        info.resourceDesc = {};
        info.resourceDesc.Dimension = static_cast<D3D12_RESOURCE_DIMENSION>(src.dimension);
        info.resourceDesc.Width = src.width;
        info.resourceDesc.Height = static_cast<UINT>(src.height);
        info.resourceDesc.DepthOrArraySize = (src.dimension == TEX_DIMENSION_TEXTURE3D) ? static_cast<UINT16>(src.depth) : static_cast<UINT16>(src.arraySize);
        info.resourceDesc.MipLevels = static_cast<UINT16>(src.mipLevels);
        info.resourceDesc.Format = static_cast<DXGI_FORMAT>(src.format);
        info.resourceDesc.SampleDesc.Count = 1;
        info.resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        info.layouts.resize(src.subresourceCount);
        info.rowCounts.resize(src.subresourceCount);
        info.rowSizes.resize(src.subresourceCount);

        uploadSize = (uploadSize + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1u) / D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        UINT64 requiredSize = 0;
        device->GetCopyableFootprints(&info.resourceDesc, 0, src.subresourceCount, uploadSize, info.layouts.data(), info.rowCounts.data(), info.rowSizes.data(), &requiredSize);
        IE_Assert(requiredSize > 0);

        for (u32 subresourceIndex = 0; subresourceIndex < src.subresourceCount; ++subresourceIndex)
        {
            const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& layout = info.layouts[subresourceIndex];
            const u64 subresourceEnd = layout.Offset + static_cast<u64>(layout.Footprint.RowPitch) * info.rowCounts[subresourceIndex] * layout.Footprint.Depth;
            uploadSize = IE_Max(uploadSize, subresourceEnd);
        }
    }
    logStep("calculate upload footprints");

    if (scene.textures.empty())
    {
        return;
    }

    IE_Assert(uploadSize <= SIZE_MAX);
    RenderDevice::UploadTemp upload{};
    const CD3DX12_HEAP_PROPERTIES uploadHeap(D3D12_HEAP_TYPE_UPLOAD);
    const CD3DX12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadSize);
    IE_Check(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &uploadDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload.resource)));
    IE_Check(upload.resource->SetName(L"Scene Texture Uploads"));

    u8* uploadData = nullptr;
    const CD3DX12_RANGE readRange(0, 0);
    IE_Check(upload.resource->Map(0, &readRange, reinterpret_cast<void**>(&uploadData)));
    logStep("create and map upload buffer");

    std::atomic<u32> nextTextureIndex = 0;
    auto copyTextures = [&]() {
        for (;;)
        {
            const u32 textureIndex = nextTextureIndex.fetch_add(1, std::memory_order_relaxed);
            if (textureIndex >= scene.textures.size())
            {
                return;
            }

            const LoadedTexture& src = scene.textures[textureIndex];
            const TextureUploadInfo& uploadInfo = uploadInfos[textureIndex];
            for (u32 subresourceIndex = 0; subresourceIndex < src.subresourceCount; ++subresourceIndex)
            {
                const IEPack::TextureSubresourceRecord& packedSubresource = src.subresources[subresourceIndex];
                IE_Assert(static_cast<size_t>(packedSubresource.byteOffset) + static_cast<size_t>(packedSubresource.byteSize) <= src.texelByteCount);

                D3D12_SUBRESOURCE_DATA sourceData;
                sourceData.pData = src.texelBytes + static_cast<size_t>(packedSubresource.byteOffset);
                sourceData.RowPitch = static_cast<LONG_PTR>(packedSubresource.rowPitch);
                sourceData.SlicePitch = static_cast<LONG_PTR>(packedSubresource.slicePitch);

                const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& layout = uploadInfo.layouts[subresourceIndex];
                D3D12_MEMCPY_DEST destinationData;
                destinationData.pData = uploadData + layout.Offset;
                destinationData.RowPitch = layout.Footprint.RowPitch;
                destinationData.SlicePitch = static_cast<SIZE_T>(layout.Footprint.RowPitch) * uploadInfo.rowCounts[subresourceIndex];
                MemcpySubresource(&destinationData, &sourceData, static_cast<SIZE_T>(uploadInfo.rowSizes[subresourceIndex]), uploadInfo.rowCounts[subresourceIndex], layout.Footprint.Depth);
            }
        }
    };

    const u32 hardwareThreadCount = IE_Max(std::thread::hardware_concurrency(), 1u);
    const u32 workerCount = IE_Min(hardwareThreadCount, static_cast<u32>(scene.textures.size()));
    Vector<std::thread> workers;
    workers.reserve(workerCount - 1u);
    for (u32 workerIndex = 1; workerIndex < workerCount; ++workerIndex)
    {
        workers.emplace_back(copyTextures);
    }
    copyTextures();
    for (std::thread& worker : workers)
    {
        worker.join();
    }
    logStep("parallel CPU staging copy");

    std::chrono::steady_clock::duration textureCreationTime{};
    std::chrono::steady_clock::duration commandRecordingTime{};
    std::chrono::steady_clock::duration srvCreationTime{};
    u32 textureIndex = 0;
    for (const LoadedTexture& src : scene.textures)
    {
        const TextureUploadInfo& uploadInfo = uploadInfos[textureIndex];

        Texture texture{};
        D3D12MA::ALLOCATION_DESC allocationDesc{};
        allocationDesc.Flags = D3D12MA::ALLOCATION_FLAG_CAN_ALIAS;
        allocationDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        std::chrono::steady_clock::time_point itemStart = std::chrono::steady_clock::now();
        IE_Check(allocator->CreateResource(&allocationDesc, &uploadInfo.resourceDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, texture.allocation.ReleaseAndGetAddressOf(),
                                           IID_PPV_ARGS(texture.resource.ReleaseAndGetAddressOf())));
        texture.state = D3D12_RESOURCE_STATE_COPY_DEST;
        texture.SetNamef(L"Scene Texture %u", textureIndex);
        textureCreationTime += std::chrono::steady_clock::now() - itemStart;

        itemStart = std::chrono::steady_clock::now();
        for (u32 subresourceIndex = 0; subresourceIndex < src.subresourceCount; ++subresourceIndex)
        {
            const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& layout = uploadInfo.layouts[subresourceIndex];
            const CD3DX12_TEXTURE_COPY_LOCATION destination(texture.resource.Get(), subresourceIndex);
            const CD3DX12_TEXTURE_COPY_LOCATION source(upload.resource.Get(), layout);
            cmd->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        }

        texture.Transition(cmd, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        commandRecordingTime += std::chrono::steady_clock::now() - itemStart;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = static_cast<DXGI_FORMAT>(src.format);
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        const bool isCubemap = (src.miscFlags & TEX_MISC_TEXTURECUBE) != 0;
        if (src.dimension == TEX_DIMENSION_TEXTURE1D)
        {
            if (src.arraySize > 1)
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1DARRAY;
                srv.Texture1DArray.ArraySize = static_cast<UINT>(src.arraySize);
                srv.Texture1DArray.MipLevels = static_cast<UINT>(src.mipLevels);
            }
            else
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
                srv.Texture1D.MipLevels = static_cast<UINT>(src.mipLevels);
            }
        }
        else if (src.dimension == TEX_DIMENSION_TEXTURE3D)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
            srv.Texture3D.MipLevels = static_cast<UINT>(src.mipLevels);
        }
        else if (isCubemap)
        {
            if (src.arraySize > 6)
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
                srv.TextureCubeArray.NumCubes = static_cast<UINT>(src.arraySize / 6);
                srv.TextureCubeArray.MipLevels = static_cast<UINT>(src.mipLevels);
            }
            else
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                srv.TextureCube.MipLevels = static_cast<UINT>(src.mipLevels);
            }
        }
        else if (src.arraySize > 1)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            srv.Texture2DArray.ArraySize = static_cast<UINT>(src.arraySize);
            srv.Texture2DArray.MipLevels = static_cast<UINT>(src.mipLevels);
        }
        else
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MipLevels = static_cast<UINT>(src.mipLevels);
        }

        itemStart = std::chrono::steady_clock::now();
        texture.srvIndex = m_BindlessHeaps.CreateSRV(texture.resource, srv);
        srvCreationTime += std::chrono::steady_clock::now() - itemStart;
        m_TxhdToSrv.push_back(texture.srvIndex);
        m_Textures.push_back(std::move(texture));
        textureIndex++;
    }
    logStep("create textures and record copies");
    IE_LogInfo("[Scene Timing] Textures details: resource creation {:.3f} ms, command recording {:.3f} ms, SRV creation {:.3f} ms", std::chrono::duration<f64, std::milli>(textureCreationTime).count(),
               std::chrono::duration<f64, std::milli>(commandRecordingTime).count(), std::chrono::duration<f64, std::milli>(srvCreationTime).count());

    const CD3DX12_RANGE writeRange(0, static_cast<SIZE_T>(uploadSize));
    upload.resource->Unmap(0, &writeRange);
    m_RenderDevice.TrackUpload(std::move(upload));
    logStep("finalize upload buffer");
    IE_LogInfo("[Scene Timing] Textures total: {:.3f} ms", std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

void SceneResources::ImportSceneSamplers(const LoadedScene& scene)
{
    m_SampToHeap.clear();
    m_SampToHeap.reserve(scene.samplers.size());

    for (const D3D12_SAMPLER_DESC& samplerDesc : scene.samplers)
    {
        m_SampToHeap.push_back(m_BindlessHeaps.CreateSampler(samplerDesc));
    }
}

void SceneResources::CreateDefaultSamplers()
{
    constexpr UINT kMaterialMaxAnisotropy = 16;
    D3D12_SAMPLER_DESC defaultWrapSampler;
    defaultWrapSampler.Filter = D3D12_FILTER_ANISOTROPIC;
    defaultWrapSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    defaultWrapSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    defaultWrapSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    defaultWrapSampler.MipLODBias = 0.0f;
    defaultWrapSampler.MinLOD = 0.0f;
    defaultWrapSampler.MaxLOD = D3D12_FLOAT32_MAX;
    defaultWrapSampler.MaxAnisotropy = kMaterialMaxAnisotropy;
    defaultWrapSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    defaultWrapSampler.BorderColor[0] = 0.0f;
    defaultWrapSampler.BorderColor[1] = 0.0f;
    defaultWrapSampler.BorderColor[2] = 0.0f;
    defaultWrapSampler.BorderColor[3] = 0.0f;
    m_DefaultWrapSamplerIdx = m_BindlessHeaps.CreateSampler(defaultWrapSampler);

    D3D12_SAMPLER_DESC linearSampler = defaultWrapSampler;
    linearSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    linearSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearSampler.MaxAnisotropy = 1;
    m_LinearSamplerIdx = m_BindlessHeaps.CreateSampler(linearSampler);
}

void SceneResources::ImportSceneMaterials(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd)
{
    IE_Assert(m_DefaultWrapSamplerIdx != UINT_MAX);

    m_Materials.clear();
    m_Materials.reserve(scene.materials.size());

    auto mapTextureIndex = [this](i32 sceneTextureIndex) -> i32 {
        if (sceneTextureIndex < 0)
        {
            return -1;
        }

        IE_Assert(static_cast<size_t>(sceneTextureIndex) < m_TxhdToSrv.size());
        return static_cast<i32>(m_TxhdToSrv[sceneTextureIndex]);
    };

    auto mapSamplerIndex = [this](i32 sceneSamplerIndex, i32 sceneTextureIndex) -> i32 {
        if (sceneTextureIndex < 0)
        {
            return -1;
        }

        if (sceneSamplerIndex < 0)
        {
            return static_cast<i32>(m_DefaultWrapSamplerIdx);
        }

        IE_Assert(static_cast<size_t>(sceneSamplerIndex) < m_SampToHeap.size());
        return static_cast<i32>(m_SampToHeap[sceneSamplerIndex]);
    };

    for (const LoadedMaterial& src : scene.materials)
    {
        Material dst;
        dst.metallicFactor = src.metallicFactor;
        dst.roughnessFactor = src.roughnessFactor;
        dst.baseColorTextureIndex = mapTextureIndex(src.baseColorTextureIndex);
        dst.baseColorSamplerIndex = mapSamplerIndex(src.baseColorSamplerIndex, src.baseColorTextureIndex);
        dst.baseColorFactor = src.baseColorFactor;
        dst.alphaMode = src.alphaMode;
        dst.alphaCutoff = src.alphaCutoff;
        dst.metallicRoughnessTextureIndex = mapTextureIndex(src.metallicRoughnessTextureIndex);
        dst.metallicRoughnessSamplerIndex = mapSamplerIndex(src.metallicRoughnessSamplerIndex, src.metallicRoughnessTextureIndex);
        dst.normalTextureIndex = mapTextureIndex(src.normalTextureIndex);
        dst.normalSamplerIndex = mapSamplerIndex(src.normalSamplerIndex, src.normalTextureIndex);
        dst.normalScale = src.normalScale;
        dst.doubleSided = src.doubleSided;
        dst.aoTextureIndex = mapTextureIndex(src.aoTextureIndex);
        dst.aoSamplerIndex = mapSamplerIndex(src.aoSamplerIndex, src.aoTextureIndex);
        dst.emissiveTextureIndex = mapTextureIndex(src.emissiveTextureIndex);
        dst.emissiveSamplerIndex = mapSamplerIndex(src.emissiveSamplerIndex, src.emissiveTextureIndex);
        dst.emissiveFactor = src.emissiveFactor;
        dst._pad0 = 0.0f;
        m_Materials.push_back(dst);
    }

    if (m_Materials.empty())
    {
        return;
    }

    BufferCreateDesc d{};
    d.sizeInBytes = static_cast<u32>(m_Materials.size() * sizeof(Material));
    d.strideInBytes = sizeof(Material);
    d.heapType = D3D12_HEAP_TYPE_DEFAULT;
    d.viewKind = BufferCreateDesc::ViewKind::Structured;
    d.createSRV = true;
    d.createUAV = false;
    d.initialData = m_Materials.data();
    d.initialDataSize = d.sizeInBytes;
    d.initialState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.finalState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.name = L"Scene Materials";
    m_MaterialsBuffer = m_RenderDevice.CreateBuffer(m_BindlessHeaps, cmd.Get(), d);
}

void SceneResources::ImportScenePrimitives(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd)
{
    const std::chrono::steady_clock::time_point totalStart = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = totalStart;
    auto logStep = [&](const char* name) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        IE_LogInfo("[Scene Timing] Primitives {}: {:.3f} ms", name, std::chrono::duration<f64, std::milli>(now - stepStart).count());
        stepStart = now;
    };

    m_Primitives.clear();
    m_Primitives.reserve(scene.primitives.size());

    const SceneFileData& source = scene.sourceData;

    auto createSceneBuffer = [&](const u64 dataSize, const wchar_t* name) {
        IE_Assert(dataSize > 0 && dataSize <= UINT32_MAX);

        BufferCreateDesc d;
        d.sizeInBytes = IE_AlignUp(static_cast<u32>(dataSize), 4u);
        d.heapType = D3D12_HEAP_TYPE_DEFAULT;
        d.viewKind = BufferCreateDesc::ViewKind::None;
        d.createSRV = false;
        d.createUAV = false;
        d.initialState = D3D12_RESOURCE_STATE_COPY_DEST;
        d.finalState = D3D12_RESOURCE_STATE_GENERIC_READ;
        d.name = name;
        return m_RenderDevice.CreateBuffer(m_BindlessHeaps, cmd.Get(), d);
    };

    struct SceneBufferUpload
    {
        const u8* data;
        u64 dataSize;
        const wchar_t* name;
        SharedPtr<Buffer>* destination;
        u64 uploadOffset;
    };

    Array<SceneBufferUpload, 6> uploads = {{
        {source.VertBlob(), source.vertBlobSize, L"Scene Vertices", &m_VerticesBuffer, 0},
        {source.IdxBlob(), source.idxBlobSize, L"Scene Indices", &m_IndicesBuffer, 0},
        {source.MshlBlob(), source.mshlBlobSize, L"Scene Meshlets", &m_MeshletsBuffer, 0},
        {source.MlvtBlob(), source.mlvtBlobSize, L"Scene Meshlet Vertices", &m_MeshletVerticesBuffer, 0},
        {source.MltrBlob(), source.mltrBlobSize, L"Scene Meshlet Triangles", &m_MeshletTrianglesBuffer, 0},
        {source.MlbdBlob(), source.mlbdBlobSize, L"Scene Meshlet Bounds", &m_MeshletBoundsBuffer, 0},
    }};

    u64 uploadSize = 0;
    for (SceneBufferUpload& uploadInfo : uploads)
    {
        IE_Assert(uploadInfo.data != nullptr);
        uploadInfo.uploadOffset = (uploadSize + 3ull) & ~3ull;
        uploadSize = uploadInfo.uploadOffset + uploadInfo.dataSize;
        *uploadInfo.destination = createSceneBuffer(uploadInfo.dataSize, uploadInfo.name);
    }

    constexpr u64 uploadChunkSize = 1024ull * 1024ull * 1024ull;
    for (u64 chunkStart = 0; chunkStart < uploadSize; chunkStart += uploadChunkSize)
    {
        const u64 chunkSize = IE_Min(uploadChunkSize, uploadSize - chunkStart);
        RenderDevice::UploadTemp upload{};
        const D3D12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(chunkSize);
        D3D12MA::ALLOCATION_DESC uploadAllocationDesc{};
        uploadAllocationDesc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
        IE_Check(m_RenderDevice.GetAllocator()->CreateResource(&uploadAllocationDesc, &uploadDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, upload.allocation.ReleaseAndGetAddressOf(),
                                                               IID_PPV_ARGS(upload.resource.ReleaseAndGetAddressOf())));
        IE_Check(upload.resource->SetName(L"Scene Geometry Upload"));

        u8* uploadData = nullptr;
        const CD3DX12_RANGE readRange(0, 0);
        IE_Check(upload.resource->Map(0, &readRange, reinterpret_cast<void**>(&uploadData)));
        for (const SceneBufferUpload& uploadInfo : uploads)
        {
            const u64 sourceStart = uploadInfo.uploadOffset;
            const u64 sourceEnd = sourceStart + uploadInfo.dataSize;
            const u64 overlapStart = IE_Max(chunkStart, sourceStart);
            const u64 overlapEnd = IE_Min(chunkStart + chunkSize, sourceEnd);
            if (overlapStart >= overlapEnd)
            {
                continue;
            }

            const u64 sourceOffset = overlapStart - sourceStart;
            const u64 chunkOffset = overlapStart - chunkStart;
            const u64 copySize = overlapEnd - overlapStart;
            std::memcpy(uploadData + chunkOffset, uploadInfo.data + sourceOffset, static_cast<size_t>(copySize));
        }
        const CD3DX12_RANGE writtenRange(0, static_cast<SIZE_T>(chunkSize));
        upload.resource->Unmap(0, &writtenRange);

        for (const SceneBufferUpload& uploadInfo : uploads)
        {
            const u64 sourceStart = uploadInfo.uploadOffset;
            const u64 sourceEnd = sourceStart + uploadInfo.dataSize;
            const u64 overlapStart = IE_Max(chunkStart, sourceStart);
            const u64 overlapEnd = IE_Min(chunkStart + chunkSize, sourceEnd);
            if (overlapStart >= overlapEnd)
            {
                continue;
            }

            const u64 sourceOffset = overlapStart - sourceStart;
            const u64 chunkOffset = overlapStart - chunkStart;
            const u64 copySize = overlapEnd - overlapStart;
            Buffer& destination = **uploadInfo.destination;
            cmd->CopyBufferRegion(destination.Get(), sourceOffset, upload.resource.Get(), chunkOffset, copySize);
        }
        m_RenderDevice.TrackUpload(std::move(upload));
    }

    for (const SceneBufferUpload& uploadInfo : uploads)
    {
        (*uploadInfo.destination)->Transition(cmd, D3D12_RESOURCE_STATE_GENERIC_READ);
    }
    logStep("create aggregate buffers");

    auto createStructuredView = [&](const SharedPtr<Buffer>& sourceBuffer, const u64 byteOffset, const u32 count, const u32 stride) {
        IE_Assert((byteOffset % stride) == 0);

        SharedPtr<Buffer> view = IE_MakeSharedPtr<Buffer>();
        view->resource = sourceBuffer->resource;
        view->state = sourceBuffer->state;
        view->numElements = count;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_UNKNOWN;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.FirstElement = byteOffset / stride;
        srv.Buffer.NumElements = count;
        srv.Buffer.StructureByteStride = stride;
        view->srvIndex = m_BindlessHeaps.CreateSRV(view->resource, srv);
        return view;
    };

    auto createRawView = [&](const SharedPtr<Buffer>& sourceBuffer, const u64 byteSize) {
        SharedPtr<Buffer> view = IE_MakeSharedPtr<Buffer>();
        view->resource = sourceBuffer->resource;
        view->state = sourceBuffer->state;
        view->numElements = IE_AlignUp(byteSize, 4u) / 4u;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_TYPELESS;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.FirstElement = 0;
        srv.Buffer.NumElements = view->numElements;
        srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        view->srvIndex = m_BindlessHeaps.CreateSRV(view->resource, srv);
        return view;
    };

    const SharedPtr<Buffer> meshletsView = createRawView(m_MeshletsBuffer, source.mshlBlobSize);
    const SharedPtr<Buffer> meshletTrianglesView = createRawView(m_MeshletTrianglesBuffer, source.mltrBlobSize);
    logStep("create shared raw views");

    IE_Assert(source.prims.size() == scene.primitives.size());
    for (u32 primitiveIndex = 0; primitiveIndex < scene.primitives.size(); ++primitiveIndex)
    {
        const LoadedPrimitive& src = scene.primitives[primitiveIndex];
        const IEPack::PrimRecord& record = source.prims[primitiveIndex];
        IE_Assert(record.meshletsByteOffset <= UINT32_MAX);
        IE_Assert(record.mlTrisByteOffset <= UINT32_MAX);

        Primitive prim{};
        prim.vertices = createStructuredView(m_VerticesBuffer, record.vertexByteOffset, src.vertexCount, sizeof(Vertex));
        prim.rtIndices = createStructuredView(m_IndicesBuffer, record.indexByteOffset, src.indexCount, sizeof(u32));
        prim.meshlets = meshletsView;
        prim.mlVerts = createStructuredView(m_MeshletVerticesBuffer, record.mlVertsByteOffset, src.meshletVertexCount, sizeof(u32));
        prim.mlTris = meshletTrianglesView;
        prim.mlBounds = createStructuredView(m_MeshletBoundsBuffer, record.mlBoundsByteOffset, src.meshletCount, sizeof(MeshletBounds));
        prim.vertexByteOffset = record.vertexByteOffset;
        prim.indexByteOffset = record.indexByteOffset;
        prim.meshletByteOffset = static_cast<u32>(record.meshletsByteOffset);
        prim.meshletTriangleByteOffset = static_cast<u32>(record.mlTrisByteOffset);
        prim.meshletCount = src.meshletCount;
        prim.localBoundsCenter = src.localBoundsCenter;
        prim.localBoundsRadius = src.localBoundsRadius;

        m_Primitives.push_back(std::move(prim));
    }
    logStep("create primitive views");
    IE_LogInfo("[Scene Timing] Primitives total: {:.3f} ms", std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - totalStart).count());
}

void SceneResources::ImportSceneInstances(const LoadedScene& scene)
{
    m_Instances = scene.instances;
    for (Primitive& primitive : m_Primitives)
    {
        primitive.materialIndex = 0;
        primitive.alphaMode = AlphaMode_Opaque;
    }

    Vector<u8> primitiveHasMaterial(m_Primitives.size(), 0);
    for (const InstanceData& instance : m_Instances)
    {
        IE_Assert(instance.primIndex < m_Primitives.size());
        IE_Assert(instance.materialIndex < m_Materials.size());

        Primitive& primitive = m_Primitives[instance.primIndex];
        const u32 alphaMode = m_Materials[instance.materialIndex].alphaMode;
        if (primitiveHasMaterial[instance.primIndex] == 0)
        {
            primitive.materialIndex = instance.materialIndex;
            primitive.alphaMode = alphaMode;
            primitiveHasMaterial[instance.primIndex] = 1;
        }
        else
        {
            IE_Assert(primitive.materialIndex == instance.materialIndex);
            IE_Assert(primitive.alphaMode == alphaMode);
        }
    }

    m_InstancesDirty = true;
}
