// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

#include <DirectXTex.h>
#include <fastgltf/types.hpp>
#include <filesystem>

namespace SceneImageLoader
{
HRESULT LoadMemory(const u8* bytes, size_t size, DirectX::ScratchImage& out, DirectX::WIC_FLAGS wicFlags);
bool LoadImageBytes(const std::filesystem::path& baseDir, const fastgltf::Asset& asset, size_t imageIndex, const u8*& bytes, size_t& size, Vector<u8>& owned);
} // namespace SceneImageLoader
