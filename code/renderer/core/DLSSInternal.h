// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <sl.h>

#include "common/Types.h"

namespace DLSSInternal
{
sl::FrameToken& GetFrameToken(u32 streamlineFrameIndex);
sl::ViewportHandle GetViewport();
sl::float4x4 ToSl(const XMFLOAT4X4& matrix);
sl::Extent MakeExtent(u32 width, u32 height);
sl::Resource MakeTextureResource(ID3D12Resource* resource, D3D12_RESOURCE_STATES state, DXGI_FORMAT format, u32 width, u32 height);
sl::Resource MakeTextureResource(ID3D12Resource* resource, D3D12_RESOURCE_STATES state, DXGI_FORMAT format);
} // namespace DLSSInternal
