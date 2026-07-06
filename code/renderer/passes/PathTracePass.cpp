// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/passes/PathTracePass.h"

#include "renderer/core/BindlessHeaps.h"
#include "renderer/core/RenderDevice.h"
#include "renderer/core/RuntimeState.h"
#include "renderer/environment/Environments.h"
#include "renderer/passes/GBuffer.h"
#include "shaders/CPUGPU.h"

namespace
{
constexpr u32 kPathTracePayloadBytes = 72u;
constexpr u32 kTriangleAttribBytes = 2u * sizeof(f32);

void RequireShaderExecutionReorderingSupport(const ComPtr<ID3D12Device14>& device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS22 options22;
    IE_Check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS22, &options22, sizeof(options22)));
    if (!options22.ShaderExecutionReorderingActuallyReorders)
    {
        IE_LogFatal("Shader execution reordering is mandatory but the device does not support it.");
        IE_Assert(false);
    }
}

u32 CalcShaderRecordSize()
{
    constexpr u32 recordAligned = IE_AlignUp(D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES, D3D12_RAYTRACING_SHADER_RECORD_BYTE_ALIGNMENT);
    return IE_AlignUp(recordAligned, D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT);
}

void CreateGlobalRootSigConstants(const ComPtr<ID3D12Device14>& device, u32 num32BitConstants, ComPtr<ID3D12RootSignature>& outRootSig)
{
    CD3DX12_ROOT_PARAMETER rootParameter;
    rootParameter.InitAsConstants(num32BitConstants, 0);

    CD3DX12_ROOT_SIGNATURE_DESC rsDesc;
    rsDesc.Init(1, &rootParameter, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED | D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED);

    CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC versioned(rsDesc);

    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    IE_Check(D3D12SerializeVersionedRootSignature(&versioned, &blob, &error));

    IE_Check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&outRootSig)));
}

void CreateShaderTable(const ComPtr<ID3D12Device14>& device, const ComPtr<ID3D12StateObjectProperties>& props, const wchar_t* tableName, const wchar_t* exportName, u32 recordSize,
                       ComPtr<ID3D12Resource>& outTable)
{
    recordSize = IE_AlignUp(recordSize, D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT);

    const CD3DX12_RESOURCE_DESC bufferDesc = CD3DX12_RESOURCE_DESC::Buffer(recordSize);
    const CD3DX12_HEAP_PROPERTIES uploadHeap = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);

    IE_Check(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&outTable)));

    IE_Check(outTable->SetName(tableName));

    u8* mappedData = nullptr;
    IE_Check(outTable->Map(0, nullptr, reinterpret_cast<void**>(&mappedData)));

    std::memset(mappedData, 0, recordSize);
    if (exportName != nullptr)
    {
        std::memcpy(mappedData, props->GetShaderIdentifier(exportName), D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
    }

    outTable->Unmap(0, nullptr);
}

PathTraceConstants BuildPathTraceConstants(const PathTracePass::PassInput& input, const Texture& outputTexture, const Texture& hitDistanceTexture)
{
    PathTraceConstants constants;
    constants.invViewProj = input.cameraFrameData.invViewProj;
    constants.cameraPos = input.cameraFrameData.position;
    constants.outputTextureIndex = outputTexture.uavIndex;
    constants.hitDistanceTextureIndex = hitDistanceTexture.uavIndex;
    constants.depthTextureIndex = input.depth.srvIndex;
    constants.albedoTextureIndex = input.gbuffer.albedo.srvIndex;
    constants.normalTextureIndex = input.gbuffer.normal.srvIndex;
    constants.normalGeoTextureIndex = input.gbuffer.normalGeo.srvIndex;
    constants.materialTextureIndex = input.gbuffer.material.srvIndex;
    constants.emissiveTextureIndex = input.gbuffer.emissive.srvIndex;
    constants.fullDimInv = XMFLOAT2(1.0f / static_cast<f32>(input.renderSize.x), 1.0f / static_cast<f32>(input.renderSize.y));
    constants.tlasIndex = input.tlasSrvIndex;
    constants.primInfoBufferIndex = input.rtPrimInfoBufferIndex;
    constants.materialsBufferIndex = input.materialsBufferIndex;
    constants.skyCubeIndex = input.skyCubeIndex;
    constants.samplerIndex = input.samplerIndex;
    constants.sunDir = input.environment.sunDir;
    constants.frameIndex = input.frameIndex;
    constants.sunColor = input.environment.sky.sunColor;
    constants.rtPathTraceSpp = g_Settings.rtPathTraceSpp;
    constants.skyIntensity = g_Settings.skyIntensity;
    constants.sunIntensity = g_Settings.sunIntensity;
    constants.sunDiskAngleDeg = IE_Clamp(input.environment.sky.sunDiskAngleDeg, 0.001f, 12.0f);
    constants.shadowMinVisibility = g_Settings.shadowMinVisibility;
    constants.specularShadowMinVisibility = g_Settings.specularShadowMinVisibility;
    constants.rtMaxBounces = g_Settings.rtMaxBounces;
    constants.rtSecondaryDirectSunProbability = g_Settings.rtSecondaryDirectSunProbability;
    constants.rtShadowsEnabled = g_Settings.rtShadowsEnabled ? 1u : 0u;
    constants.rtUse2StateOmmRays = g_Settings.rtUse2StateOmmRays ? 1u : 0u;
    constants.rtOmmsEnabled = g_Settings.rtOmmsEnabled ? 1u : 0u;
    constants.rtSerEnabled = g_Settings.rtSerEnabled ? 1u : 0u;
    constants.debugViewMode = g_Settings.lightingDebugMode;
    constants.debugMeshletColorEnabled = g_Settings.debugMeshletColor ? 1u : 0u;
    constants._padPathTrace1 = 0u;
    constants._padPathTrace2 = 0u;
    return constants;
}

} // namespace

void PathTracePass::CreateResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps, const XMUINT2& renderSize)
{
    auto createPathTraceTexture = [&](Texture& texture, DXGI_FORMAT format, const wchar_t* name) {
        RenderDevice::Texture2DCreateDesc desc{};
        desc.size = renderSize;
        desc.format = format;
        desc.resourceFlags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.initialState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        desc.createUAV = true;
        desc.name = name;
        renderDevice.CreateTexture2D(bindlessHeaps, texture, desc);
    };

    createPathTraceTexture(m_OutputTexture, DXGI_FORMAT_R16G16B16A16_FLOAT, L"Path-Traced Lighting");
    createPathTraceTexture(m_HitDistanceTexture, DXGI_FORMAT_R16_FLOAT, L"Path-Traced Lighting Specular Hit Distance");
}

void PathTracePass::InvalidateDescriptorIndices()
{
    m_OutputTexture.InvalidateDescriptors();
    m_HitDistanceTexture.InvalidateDescriptors();
}

void PathTracePass::CreatePipelines(const ComPtr<ID3D12Device14>& device)
{
    RequireShaderExecutionReorderingSupport(device);

    Shader::ReloadOrCreate(m_Shader, IE_SHADER_TYPE_LIB, "systems/raytracing/lighting/path_trace.rt.hlsl", {});
    CreateGlobalRootSigConstants(device, sizeof(PathTraceConstants) / sizeof(u32), m_RootSig);

    CD3DX12_STATE_OBJECT_DESC raytracingPipeline{D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE};

    auto* lib = raytracingPipeline.CreateSubobject<CD3DX12_DXIL_LIBRARY_SUBOBJECT>();
    const D3D12_SHADER_BYTECODE libdxil = m_Shader->GetBytecode();
    lib->SetDXILLibrary(&libdxil);
    lib->DefineExport(L"Raygen");
    lib->DefineExport(L"AnyHit");
    lib->DefineExport(L"ClosestHit");

    auto* hitGroup = raytracingPipeline.CreateSubobject<CD3DX12_HIT_GROUP_SUBOBJECT>();
    hitGroup->SetAnyHitShaderImport(L"AnyHit");
    hitGroup->SetClosestHitShaderImport(L"ClosestHit");
    hitGroup->SetHitGroupExport(L"HitGroup");
    hitGroup->SetHitGroupType(D3D12_HIT_GROUP_TYPE_TRIANGLES);

    auto* shaderConfig = raytracingPipeline.CreateSubobject<CD3DX12_RAYTRACING_SHADER_CONFIG_SUBOBJECT>();
    shaderConfig->Config(kPathTracePayloadBytes, kTriangleAttribBytes);

    auto* globalRootSignature = raytracingPipeline.CreateSubobject<CD3DX12_GLOBAL_ROOT_SIGNATURE_SUBOBJECT>();
    globalRootSignature->SetRootSignature(m_RootSig.Get());

    auto* pipelineConfig = raytracingPipeline.CreateSubobject<CD3DX12_RAYTRACING_PIPELINE_CONFIG1_SUBOBJECT>();
    pipelineConfig->Config(1, D3D12_RAYTRACING_PIPELINE_FLAG_ALLOW_OPACITY_MICROMAPS);

    IE_Check(device->CreateStateObject(raytracingPipeline, IID_PPV_ARGS(&m_DxrStateObject)));

    ComPtr<ID3D12StateObjectProperties> props;
    IE_Check(m_DxrStateObject.As(&props));

    const u32 shaderRecordSize = CalcShaderRecordSize();
    CreateShaderTable(device, props, L"PathTrace/RayGenShaderTable", L"Raygen", shaderRecordSize, m_RayGenShaderTable);
    CreateShaderTable(device, props, L"PathTrace/MissShaderTable", nullptr, shaderRecordSize, m_MissShaderTable);
    CreateShaderTable(device, props, L"PathTrace/HitGroupShaderTable", L"HitGroup", shaderRecordSize, m_HitGroupShaderTable);
}

void PathTracePass::Pass(const ComPtr<ID3D12GraphicsCommandList7>& cmd, GpuTimers& gpuTimers, const BindlessHeaps& bindlessHeaps, const PassInput& input)
{
    const Array<ID3D12DescriptorHeap*, 2> descriptorHeaps = bindlessHeaps.GetDescriptorHeaps();
    cmd->SetDescriptorHeaps(descriptorHeaps.size(), descriptorHeaps.data());

    D3D12_DISPATCH_RAYS_DESC dispatchRayDesc{};
    dispatchRayDesc.RayGenerationShaderRecord.StartAddress = m_RayGenShaderTable->GetGPUVirtualAddress();
    dispatchRayDesc.RayGenerationShaderRecord.SizeInBytes = m_RayGenShaderTable->GetDesc().Width;
    dispatchRayDesc.MissShaderTable.StartAddress = m_MissShaderTable->GetGPUVirtualAddress();
    dispatchRayDesc.MissShaderTable.SizeInBytes = m_MissShaderTable->GetDesc().Width;
    dispatchRayDesc.MissShaderTable.StrideInBytes = m_MissShaderTable->GetDesc().Width;
    dispatchRayDesc.HitGroupTable.StartAddress = m_HitGroupShaderTable->GetGPUVirtualAddress();
    dispatchRayDesc.HitGroupTable.SizeInBytes = m_HitGroupShaderTable->GetDesc().Width;
    dispatchRayDesc.HitGroupTable.StrideInBytes = m_HitGroupShaderTable->GetDesc().Width;

    dispatchRayDesc.Width = input.renderSize.x;
    dispatchRayDesc.Height = input.renderSize.y;
    dispatchRayDesc.Depth = 1;

    const PathTraceConstants constants = BuildPathTraceConstants(input, m_OutputTexture, m_HitDistanceTexture);

    GPU_MARKER_BEGIN(cmd, gpuTimers, "Path-Traced Lighting");
    {
        m_OutputTexture.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        m_HitDistanceTexture.Transition(cmd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        cmd->SetComputeRootSignature(m_RootSig.Get());
        cmd->SetPipelineState1(m_DxrStateObject.Get());
        cmd->SetComputeRoot32BitConstants(0, sizeof(PathTraceConstants) / sizeof(u32), &constants, 0);

        cmd->DispatchRays(&dispatchRayDesc);

        m_OutputTexture.UavBarrier(cmd);
        m_HitDistanceTexture.UavBarrier(cmd);
        m_OutputTexture.Transition(cmd, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        m_HitDistanceTexture.Transition(cmd, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    GPU_MARKER_END(cmd, gpuTimers);
}

Texture& PathTracePass::GetOutputTexture()
{
    return m_OutputTexture;
}

const Texture& PathTracePass::GetOutputTexture() const
{
    return m_OutputTexture;
}

const Texture& PathTracePass::GetHitDistanceTexture() const
{
    return m_HitDistanceTexture;
}
