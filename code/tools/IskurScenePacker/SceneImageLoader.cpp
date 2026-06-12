// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "tools/IskurScenePacker/SceneImageLoader.h"

#include <cstring>
#include <fastgltf/base64.hpp>
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <fstream>
#include <string_view>

namespace fs = std::filesystem;

namespace
{
bool DecodeDataUri(const fastgltf::URIView& uri, Vector<u8>& out)
{
    if (!uri.isDataUri())
    {
        return false;
    }

    const std::string_view raw = uri.string();
    const auto comma = raw.find(',');
    if (comma == std::string_view::npos)
    {
        return false;
    }

    const std::string_view meta = raw.substr(5, comma - 5);
    const std::string_view data = raw.substr(comma + 1);
    if (meta.find(";base64") != std::string_view::npos)
    {
        auto decoded = fastgltf::base64::decode(data);
        out.assign(decoded.begin(), decoded.end());
        return true;
    }

    String decoded(data);
    fastgltf::URI::decodePercents(decoded);
    out.assign(decoded.begin(), decoded.end());
    return true;
}

bool LoadUriBytes(const fastgltf::URIView& uri, const fs::path& baseDir, Vector<u8>& owned)
{
    if (uri.isDataUri())
    {
        return DecodeDataUri(uri, owned);
    }

    String path = String(uri.string());
    fastgltf::URI::decodePercents(path);
    const fs::path filePath = baseDir / fs::u8path(path);
    std::ifstream file(filePath, std::ios::binary);
    if (!file.good())
    {
        return false;
    }

    file.seekg(0, std::ios::end);
    const size_t size = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);
    owned.resize(size);
    file.read(reinterpret_cast<char*>(owned.data()), static_cast<std::streamsize>(size));
    return file.good();
}

bool LoadBufferViewBytes(const fastgltf::Asset& asset, const fastgltf::BufferView& view, const fs::path& baseDir, const u8*& bytes, size_t& size, Vector<u8>& owned)
{
    if (view.bufferIndex >= asset.buffers.size())
    {
        return false;
    }

    const auto& buffer = asset.buffers[view.bufferIndex];
    const size_t offset = view.byteOffset;
    const size_t length = view.byteLength;

    auto setView = [&](const u8* data, size_t dataSize) -> bool {
        if (offset + length > dataSize)
        {
            return false;
        }
        bytes = data + offset;
        size = length;
        return true;
    };

    return std::visit(fastgltf::visitor{
                          [&](const fastgltf::sources::Array& array) -> bool { return setView(reinterpret_cast<const u8*>(array.bytes.data()), array.bytes.size_bytes()); },
                          [&](const fastgltf::sources::Vector& vector) -> bool { return setView(reinterpret_cast<const u8*>(vector.bytes.data()), vector.bytes.size()); },
                          [&](const fastgltf::sources::ByteView& byteView) -> bool { return setView(reinterpret_cast<const u8*>(byteView.bytes.data()), byteView.bytes.size()); },
                          [&](const fastgltf::sources::URI& uri) -> bool {
                              if (!LoadUriBytes(uri.uri, baseDir, owned))
                              {
                                  return false;
                              }
                              return setView(owned.data(), owned.size());
                          },
                          [&](auto&) -> bool { return false; },
                      },
                      buffer.data);
}
} // namespace

HRESULT SceneImageLoader::LoadMemory(const u8* bytes, size_t size, DirectX::ScratchImage& out, DirectX::WIC_FLAGS wicFlags)
{
    if (size >= 4 && bytes[0] == 'D' && bytes[1] == 'D' && bytes[2] == 'S' && bytes[3] == ' ')
    {
        return DirectX::LoadFromDDSMemory(bytes, size, DirectX::DDS_FLAGS_NONE, nullptr, out);
    }
    if (size >= 10 && std::memcmp(bytes, "#?RADIANCE", 10) == 0)
    {
        return DirectX::LoadFromHDRMemory(bytes, size, nullptr, out);
    }
    return DirectX::LoadFromWICMemory(bytes, size, wicFlags, nullptr, out);
}

bool SceneImageLoader::LoadImageBytes(const fs::path& baseDir, const fastgltf::Asset& asset, size_t imageIndex, const u8*& bytes, size_t& size, Vector<u8>& owned)
{
    if (imageIndex >= asset.images.size())
    {
        return false;
    }

    const auto& image = asset.images[imageIndex];
    return std::visit(fastgltf::visitor{
                          [&](const fastgltf::sources::URI& uri) -> bool {
                              if (!LoadUriBytes(uri.uri, baseDir, owned))
                              {
                                  return false;
                              }
                              bytes = owned.data();
                              size = owned.size();
                              return true;
                          },
                          [&](const fastgltf::sources::Array& array) -> bool {
                              bytes = reinterpret_cast<const u8*>(array.bytes.data());
                              size = array.bytes.size_bytes();
                              return true;
                          },
                          [&](const fastgltf::sources::Vector& vector) -> bool {
                              bytes = reinterpret_cast<const u8*>(vector.bytes.data());
                              size = vector.bytes.size();
                              return true;
                          },
                          [&](const fastgltf::sources::ByteView& byteView) -> bool {
                              bytes = reinterpret_cast<const u8*>(byteView.bytes.data());
                              size = byteView.bytes.size();
                              return true;
                          },
                          [&](const fastgltf::sources::BufferView& view) -> bool {
                              if (view.bufferViewIndex >= asset.bufferViews.size())
                              {
                                  return false;
                              }
                              return LoadBufferViewBytes(asset, asset.bufferViews[view.bufferViewIndex], baseDir, bytes, size, owned);
                          },
                          [&](auto&) -> bool { return false; },
                      },
                      image.data);
}
