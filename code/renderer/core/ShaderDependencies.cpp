// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/ShaderDependencies.h"

#include "common/UtfConversion.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>

namespace
{
constexpr u64 kFnvOffsetBasis = 14695981039346656037ull;
constexpr u64 kFnvPrime = 1099511628211ull;

class TrackingIncludeHandler final : public IDxcIncludeHandler
{
  public:
    TrackingIncludeHandler(ComPtr<IDxcIncludeHandler> defaultHandler, Vector<String>& dependencies) : m_DefaultHandler(std::move(defaultHandler)), m_Dependencies(dependencies)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interfaceId, void** object) override
    {
        if (object == nullptr)
        {
            return E_POINTER;
        }

        if (interfaceId == __uuidof(IUnknown) || interfaceId == __uuidof(IDxcIncludeHandler))
        {
            *object = static_cast<IDxcIncludeHandler*>(this);
            AddRef();
            return S_OK;
        }

        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++m_ReferenceCount;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG referenceCount = --m_ReferenceCount;
        if (referenceCount == 0)
        {
            delete this;
        }
        return referenceCount;
    }

    HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR filename, IDxcBlob** includeSource) override
    {
        const HRESULT result = m_DefaultHandler->LoadSource(filename, includeSource);
        if (SUCCEEDED(result) && includeSource != nullptr && *includeSource != nullptr)
        {
            m_Dependencies.push_back(WideToUtf8(filename));
        }
        return result;
    }

  private:
    std::atomic<ULONG> m_ReferenceCount = 1;
    ComPtr<IDxcIncludeHandler> m_DefaultHandler;
    Vector<String>& m_Dependencies;
};

void HashBytes(u64& hash, const void* data, const size_t size)
{
    const u8* bytes = static_cast<const u8*>(data);
    for (size_t i = 0; i < size; ++i)
    {
        hash ^= bytes[i];
        hash *= kFnvPrime;
    }
}

void HashString(u64& hash, const String& text)
{
    if (!text.empty())
    {
        HashBytes(hash, text.data(), text.size());
    }

    constexpr u8 separator = 0xFF;
    HashBytes(hash, &separator, sizeof(separator));
}

void HashDefines(u64& hash, const Vector<String>& defines)
{
    const u32 defineCount = static_cast<u32>(defines.size());
    HashBytes(hash, &defineCount, sizeof(defineCount));
    for (const String& define : defines)
    {
        HashString(hash, define);
    }
}

bool ReadFileBytes(const std::filesystem::path& path, Vector<u8>& bytes)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        return false;
    }

    const std::streamsize size = file.tellg();
    if (size < 0)
    {
        return false;
    }

    bytes.resize(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    return size == 0 || file.read(reinterpret_cast<char*>(bytes.data()), size).good();
}

String MakePathKey(std::filesystem::path path)
{
    std::error_code error;
    path = std::filesystem::absolute(path, error).lexically_normal();

    const std::u8string utf8Path = path.generic_u8string();
    String key;
    key.reserve(utf8Path.size());
    for (const char8_t character : utf8Path)
    {
        key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
    }
    return key;
}

std::filesystem::path ResolveShaderPath(const String& filename)
{
    std::filesystem::path path(Utf8ToWide(filename));
    if (path.is_absolute())
    {
        return path;
    }

    std::error_code error;
    if (std::filesystem::exists(path, error))
    {
        return path;
    }

    path = std::filesystem::path(L"data/shaders") / path;
    return path;
}
} // namespace

HRESULT CreateTrackingDxcIncludeHandler(IDxcUtils* utils, Vector<String>& dependencies, ComPtr<IDxcIncludeHandler>& outHandler)
{
    ComPtr<IDxcIncludeHandler> defaultHandler;
    const HRESULT result = utils->CreateDefaultIncludeHandler(&defaultHandler);
    if (FAILED(result))
    {
        return result;
    }

    dependencies.clear();
    outHandler.Attach(new TrackingIncludeHandler(std::move(defaultHandler), dependencies));
    return S_OK;
}

ShaderSourceHashResult ComputeShaderSourceHash(const u8 shaderType, const String& filename, const Vector<String>& defines, const Vector<String>& dependencies)
{
    ShaderSourceHashResult result;
    result.hash = kFnvOffsetBasis;
    HashBytes(result.hash, &shaderType, sizeof(shaderType));
    HashDefines(result.hash, defines);

    Vector<String> files = dependencies;
    files.push_back(filename);
    std::sort(files.begin(), files.end(), [](const String& a, const String& b) { return MakePathKey(ResolveShaderPath(a)) < MakePathKey(ResolveShaderPath(b)); });
    files.erase(std::unique(files.begin(), files.end(), [](const String& a, const String& b) { return MakePathKey(ResolveShaderPath(a)) == MakePathKey(ResolveShaderPath(b)); }), files.end());

    for (const String& file : files)
    {
        const std::filesystem::path path = ResolveShaderPath(file);
        Vector<u8> bytes;
        if (!ReadFileBytes(path, bytes))
        {
            return result;
        }

        HashString(result.hash, MakePathKey(path));
        if (!bytes.empty())
        {
            HashBytes(result.hash, bytes.data(), bytes.size());
        }
    }

    result.valid = true;
    return result;
}
