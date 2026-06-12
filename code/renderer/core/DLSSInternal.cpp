// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/DLSSInternal.h"

#include "renderer/core/Streamline.h"

sl::FrameToken& DLSSInternal::GetFrameToken(const u32 streamlineFrameIndex)
{
    sl::FrameToken* frame = nullptr;
    Streamline::CheckResult(slGetNewFrameToken(frame, &streamlineFrameIndex));
    IE_Assert(frame != nullptr);
    return *frame;
}

sl::ViewportHandle DLSSInternal::GetViewport()
{
    return sl::ViewportHandle(0u);
}

sl::float4x4 DLSSInternal::ToSl(const XMFLOAT4X4& matrix)
{
    sl::float4x4 result;
    result[0] = {matrix._11, matrix._12, matrix._13, matrix._14};
    result[1] = {matrix._21, matrix._22, matrix._23, matrix._24};
    result[2] = {matrix._31, matrix._32, matrix._33, matrix._34};
    result[3] = {matrix._41, matrix._42, matrix._43, matrix._44};
    return result;
}

sl::Extent DLSSInternal::MakeExtent(const u32 width, const u32 height)
{
    sl::Extent extent;
    extent.left = 0;
    extent.top = 0;
    extent.width = width;
    extent.height = height;
    return extent;
}

sl::Resource DLSSInternal::MakeTextureResource(ID3D12Resource* resource, const D3D12_RESOURCE_STATES state, const DXGI_FORMAT format, const u32 width, const u32 height)
{
    sl::Resource result(sl::ResourceType::eTex2d, resource, static_cast<u32>(state));
    result.width = width;
    result.height = height;
    result.nativeFormat = static_cast<u32>(format);
    result.mipLevels = 1;
    result.arrayLayers = 1;
    return result;
}

sl::Resource DLSSInternal::MakeTextureResource(ID3D12Resource* resource, const D3D12_RESOURCE_STATES state, const DXGI_FORMAT format)
{
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    return MakeTextureResource(resource, state, format, static_cast<u32>(desc.Width), desc.Height);
}
