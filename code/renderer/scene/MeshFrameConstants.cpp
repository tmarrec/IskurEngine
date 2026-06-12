// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/MeshFrameConstants.h"

#include "common/Asserts.h"
#include "common/MathUtils.h"
#include "renderer/core/Buffer.h"
#include "renderer/core/Constants.h"
#include "renderer/core/RenderDevice.h"
#include "shaders/CPUGPU.h"

#include <cmath>
#include <cstring>

void MeshFrameConstants::Create(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps)
{
    m_Stride = IE_AlignUp(sizeof(VertexConstants), 256);

    BufferCreateDesc d{};
    d.sizeInBytes = m_Stride * IE_Constants::frameInFlightCount;
    d.heapType = D3D12_HEAP_TYPE_UPLOAD;
    d.viewKind = BufferCreateDesc::ViewKind::None;
    d.createSRV = false;
    d.createUAV = false;
    d.initialState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.finalState = D3D12_RESOURCE_STATE_GENERIC_READ;
    d.name = L"Mesh Frame Constants";
    m_Buffer = renderDevice.CreateBuffer(bindlessHeaps, nullptr, d);
    IE_Check(m_Buffer->Map(0, nullptr, reinterpret_cast<void**>(&m_Mapped)));
}

void MeshFrameConstants::Terminate()
{
    if (m_Buffer && m_Buffer->resource && m_Mapped)
    {
        m_Buffer->Unmap(0, nullptr);
        m_Mapped = nullptr;
    }
}

void MeshFrameConstants::Upload(const UploadInput& input)
{
    const f32 renderScale = static_cast<f32>(input.renderSize.x) / static_cast<f32>(input.presentSize.x);

    VertexConstants constants;
    constants.cameraPos = input.cameraFrameData.position;
    constants.gpuFrustumCullingEnabled = input.gpuFrustumCullingEnabled ? 1u : 0u;
    constants.gpuBackfaceCullingEnabled = input.gpuBackfaceCullingEnabled ? 1u : 0u;
    constants.materialTextureMipBias = std::log2(renderScale);
    constants._padVertexConstants0 = 0u;
    constants._padVertexConstants1 = 0u;
    constants.viewProj = input.cameraFrameData.viewProj;
    constants.view = input.cameraFrameData.view;
    constants.viewProjNoJ = input.cameraFrameData.viewProjNoJ;
    constants.prevViewProjNoJ = input.cameraFrameData.prevViewProjNoJ;
    std::memcpy(constants.planes, input.cameraFrameData.frustumCullingPlanes, sizeof(input.cameraFrameData.frustumCullingPlanes));
    std::memcpy(m_Mapped + input.frameInFlightIdx * m_Stride, &constants, sizeof(constants));
}

D3D12_GPU_VIRTUAL_ADDRESS MeshFrameConstants::GetGpuAddress(const u32 frameInFlightIdx) const
{
    return m_Buffer->GetGPUVirtualAddress() + static_cast<u64>(frameInFlightIdx) * m_Stride;
}
