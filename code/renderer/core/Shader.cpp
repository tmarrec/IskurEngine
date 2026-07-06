// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/Shader.h"

#include <format>
#include <string>
#include <utility>

#include "common/CommandLineArguments.h"
#include "common/UtfConversion.h"
#include "renderer/core/RuntimeState.h"
#include "renderer/core/ShaderDependencies.h"

namespace
{
struct DxcContext
{
    ComPtr<IDxcLibrary> library;
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcUtils> utils;
    HRESULT initHr = S_OK;
    const char* initContext = nullptr;
    bool initialized = false;
};

struct ShaderCompileResult
{
    ComPtr<IDxcBlob> blob;
    String errorLog;
    Vector<String> dependencies;
    bool ok : 1;
};

Shader::ReloadStats g_ShaderReloadStats;

u32 ShaderModelMajor(const D3D_SHADER_MODEL shaderModel)
{
    return (static_cast<u32>(shaderModel) >> 4) & 0xF;
}

u32 ShaderModelMinor(const D3D_SHADER_MODEL shaderModel)
{
    return static_cast<u32>(shaderModel) & 0xF;
}

String FormatShaderModelName(const D3D_SHADER_MODEL shaderModel)
{
    if (static_cast<u32>(shaderModel) == 0u)
    {
        return "unknown";
    }

    return std::format("{}.{}", ShaderModelMajor(shaderModel), ShaderModelMinor(shaderModel));
}

DxcContext& GetDxcContext()
{
    static DxcContext ctx = [] {
        DxcContext c{};

        c.initHr = DxcCreateInstance(CLSID_DxcLibrary, IID_PPV_ARGS(&c.library));
        if (!IE_Try(c.initHr))
        {
            c.initContext = "DxcCreateInstance(CLSID_DxcLibrary)";
            return c;
        }

        c.initHr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&c.compiler));
        if (!IE_Try(c.initHr))
        {
            c.initContext = "DxcCreateInstance(CLSID_DxcCompiler)";
            return c;
        }

        c.initHr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&c.utils));
        if (!IE_Try(c.initHr))
        {
            c.initContext = "DxcCreateInstance(CLSID_DxcUtils)";
            return c;
        }

        c.initialized = true;
        return c;
    }();

    return ctx;
}

const wchar_t* ToTargetPrefix(const ShaderType type)
{
    switch (type)
    {
    case IE_SHADER_TYPE_VERTEX:
        return L"vs";
    case IE_SHADER_TYPE_PIXEL:
        return L"ps";
    case IE_SHADER_TYPE_COMPUTE:
        return L"cs";
    case IE_SHADER_TYPE_MESH:
        return L"ms";
    case IE_SHADER_TYPE_AMPLIFICATION:
        return L"as";
    case IE_SHADER_TYPE_LIB:
        return L"lib";
    }
    return L"undefined";
}

std::wstring MakeTargetName(const ShaderType type)
{
    return std::format(L"{}_{}_{}", ToTargetPrefix(type), ShaderModelMajor(ShaderRequirements::kRequiredShaderModel), ShaderModelMinor(ShaderRequirements::kRequiredShaderModel));
}

ShaderCompileResult Fail(HRESULT hr, const char* context, ShaderCompileResult& result)
{
    LPSTR errorMessage = nullptr;
    String msg;

    if (FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM, nullptr, hr, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPSTR>(&errorMessage), 0, nullptr) == 0)
    {
        msg = "Unknown error.";
    }
    else
    {
        msg = errorMessage;
        LocalFree(errorMessage);
    }

    result.ok = false;
    result.errorLog = String(context) + " failed with HRESULT 0x" + std::format("{:08X}", static_cast<unsigned long>(hr)) + " : " + msg;
    return result;
}

ShaderCompileResult CompileShader(ShaderType type, const String& filename, const Vector<String>& defines)
{
    ShaderCompileResult result;

    DxcContext& dxc = GetDxcContext();
    if (!dxc.initialized)
    {
        return Fail(dxc.initHr, dxc.initContext ? dxc.initContext : "DXC init", result);
    }

    HRESULT hr = S_OK;
    u32 codePage = CP_UTF8;
    ComPtr<IDxcBlobEncoding> sourceBlob;

    const std::wstring filenameWide = Utf8ToWide(filename);
    const std::wstring shaderPath = L"data/shaders/" + filenameWide;
    const std::wstring targetName = MakeTargetName(type);
    hr = dxc.library->CreateBlobFromFile(shaderPath.c_str(), &codePage, &sourceBlob);
    if (!IE_Try(hr))
    {
        return Fail(hr, "CreateBlobFromFile", result);
    }

    DxcBuffer sourceBuffer;
    sourceBuffer.Ptr = sourceBlob->GetBufferPointer();
    sourceBuffer.Size = sourceBlob->GetBufferSize();
    sourceBuffer.Encoding = 0;

    Vector<std::wstring> defineArgs;
    defineArgs.reserve(defines.size());
    for (const String& define : defines)
    {
        defineArgs.push_back(L"-D" + Utf8ToWide(define));
    }

    Vector<LPCWSTR> arguments;
    arguments.push_back(filenameWide.c_str());
    switch (type)
    {
    case IE_SHADER_TYPE_AMPLIFICATION:
    case IE_SHADER_TYPE_MESH:
    case IE_SHADER_TYPE_PIXEL:
    case IE_SHADER_TYPE_VERTEX:
    case IE_SHADER_TYPE_COMPUTE:
        arguments.push_back(L"-E");
        arguments.push_back(L"main");
        break;
    case IE_SHADER_TYPE_LIB:
        break;
    }
    arguments.push_back(L"-T");
    arguments.push_back(targetName.c_str());
    arguments.push_back(L"-I");
    arguments.push_back(L"data/shaders");
    for (const std::wstring& arg : defineArgs)
    {
        arguments.push_back(arg.data());
    }
    arguments.push_back(L"-enable-16bit-types");
    arguments.push_back(L"-Zpr");
    bool embedDebugInfo = GetCommandLineArguments().nsight;
#ifdef _DEBUG
    embedDebugInfo = true;
#endif
    if (embedDebugInfo)
    {
        arguments.push_back(L"-Zi");
        arguments.push_back(L"-Qembed_debug");
    }

    ComPtr<IDxcIncludeHandler> includeHandler;
    hr = CreateTrackingDxcIncludeHandler(dxc.utils.Get(), result.dependencies, includeHandler);
    if (!IE_Try(hr))
    {
        return Fail(hr, "IDxcUtils::CreateDefaultIncludeHandler", result);
    }

    ComPtr<IDxcResult> compileResult;
    hr = dxc.compiler->Compile(&sourceBuffer, arguments.data(), static_cast<u32>(arguments.size()), includeHandler.Get(), IID_PPV_ARGS(&compileResult));
    if (!IE_Try(hr))
    {
        return Fail(hr, "IDxcCompiler3::Compile", result);
    }

    ComPtr<IDxcBlobUtf8> errors;
    hr = compileResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    if (!IE_Try(hr))
    {
        return Fail(hr, "IDxcResult::GetOutput(DXC_OUT_ERRORS)", result);
    }

    if (errors && errors->GetStringLength() > 0)
    {
        const char* msgPtr = errors->GetStringPointer();
        const size_t msgLen = errors->GetStringLength();
        result.errorLog.assign(msgPtr, msgPtr + msgLen);
    }

    HRESULT status = S_OK;
    hr = compileResult->GetStatus(&status);
    if (!IE_Try(hr))
    {
        return Fail(hr, "IDxcResult::GetStatus", result);
    }

    if (!IE_Try(status))
    {
        if (result.errorLog.empty())
        {
            result.errorLog = "Shader compilation failed with no diagnostic output.";
        }
        result.ok = false;
        return result;
    }

    ComPtr<IDxcBlob> code;
    hr = compileResult->GetResult(&code);
    if (!IE_Try(hr))
    {
        return Fail(hr, "IDxcResult::GetResult", result);
    }

    result.ok = true;
    result.blob = code;
    return result;
}
} // namespace

void Shader::VerifyRequiredShaderModelSupport(const ComPtr<ID3D12Device14>& device)
{
    D3D12_FEATURE_DATA_SHADER_MODEL requestedShaderModel;
    requestedShaderModel.HighestShaderModel = ShaderRequirements::kRequiredShaderModel;
    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &requestedShaderModel, sizeof(requestedShaderModel))) &&
        requestedShaderModel.HighestShaderModel >= ShaderRequirements::kRequiredShaderModel)
    {
        return;
    }

    D3D12_FEATURE_DATA_SHADER_MODEL highestShaderModel;
    highestShaderModel.HighestShaderModel = D3D_HIGHEST_SHADER_MODEL;
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &highestShaderModel, sizeof(highestShaderModel))))
    {
        highestShaderModel.HighestShaderModel = static_cast<D3D_SHADER_MODEL>(0);
    }

    IE_LogFatal("Shader Model {} is required but the device only supports {}.", FormatShaderModelName(ShaderRequirements::kRequiredShaderModel),
                FormatShaderModelName(highestShaderModel.HighestShaderModel));
    IE_Assert(false);
}

Shader::Shader(ShaderType type, String filename, Vector<String> defines) : m_Type(type), m_Filename(std::move(filename)), m_Defines(std::move(defines))
{
    const ShaderCompileResult result = CompileShader(type, m_Filename, m_Defines);
    if (!result.ok)
    {
        m_Valid = false;
        m_ErrorLog = result.errorLog;
        return;
    }

    m_Blob = result.blob;
    m_Valid = true;
    m_ErrorLog.clear();

    m_Dependencies = result.dependencies;
    const ShaderSourceHashResult sourceHash = ComputeShaderSourceHash(static_cast<u8>(m_Type), m_Filename, m_Defines, m_Dependencies);
    m_SourceHash = sourceHash.hash;
    m_SourceHashValid = sourceHash.valid;
}

bool Shader::Reload(bool& outDidReload)
{
    const ShaderSourceHashResult sourceHash = ComputeShaderSourceHash(static_cast<u8>(m_Type), m_Filename, m_Defines, m_Dependencies);
    if (sourceHash.valid && m_SourceHashValid && sourceHash.hash == m_SourceHash)
    {
        outDidReload = false;
        return true;
    }

    const ShaderCompileResult result = CompileShader(m_Type, m_Filename, m_Defines);
    if (!result.ok)
    {
        outDidReload = false;
        m_ErrorLog = result.errorLog;
        IE_LogError("Shader reload failed for {}:\n{}\n", m_Filename, m_ErrorLog);
        g_Stats.shadersCompilationSuccess = false;
        return false;
    }

    m_Blob = result.blob;
    m_Valid = true;
    m_ErrorLog.clear();
    m_Dependencies = result.dependencies;
    const ShaderSourceHashResult compiledSourceHash = ComputeShaderSourceHash(static_cast<u8>(m_Type), m_Filename, m_Defines, m_Dependencies);
    m_SourceHash = compiledSourceHash.hash;
    m_SourceHashValid = compiledSourceHash.valid;
    m_CachedRootSig.Reset();
    m_CachedRootSigDevice = nullptr;
    outDidReload = true;
    return true;
}

bool Shader::ReloadOrCreate(SharedPtr<Shader>& shader, ShaderType type, const String& filename, const Vector<String>& defines)
{
    g_ShaderReloadStats.total++;

    auto LogCompileFailure = [&](const SharedPtr<Shader>& failedShader) {
        g_ShaderReloadStats.failed++;
        IE_LogError("Shader compile failed for {}:\n{}\n", filename, failedShader->GetErrorLog());
        g_Stats.shadersCompilationSuccess = false;
    };

    if (!shader)
    {
        SharedPtr<Shader> candidate = IE_MakeSharedPtr<Shader>(type, filename, defines);
        if (!candidate->IsValid())
        {
            LogCompileFailure(candidate);
            return false;
        }

        g_ShaderReloadStats.reloaded++;
        shader = std::move(candidate);
        return true;
    }

    const bool isSameConfig = shader->m_Type == type && shader->m_Filename == filename && shader->m_Defines == defines;
    if (isSameConfig)
    {
        bool didReload = false;
        const bool success = shader->Reload(didReload);
        if (!success)
        {
            g_ShaderReloadStats.failed++;
            return false;
        }

        if (didReload)
        {
            g_ShaderReloadStats.reloaded++;
        }
        else
        {
            g_ShaderReloadStats.skipped++;
        }

        return true;
    }

    SharedPtr<Shader> candidate = IE_MakeSharedPtr<Shader>(type, filename, defines);
    if (!candidate->IsValid())
    {
        LogCompileFailure(candidate);
        return false;
    }

    g_ShaderReloadStats.reloaded++;
    shader = std::move(candidate);
    return true;
}

void Shader::ResetReloadStats()
{
    g_ShaderReloadStats = {};
}

Shader::ReloadStats Shader::GetReloadStats()
{
    return g_ShaderReloadStats;
}

D3D12_SHADER_BYTECODE Shader::GetBytecode() const
{
    IE_Assert(m_Valid && m_Blob && m_Blob->GetBufferSize() > 0);
    D3D12_SHADER_BYTECODE bytecode;
    bytecode.pShaderBytecode = m_Blob->GetBufferPointer();
    bytecode.BytecodeLength = m_Blob->GetBufferSize();
    return bytecode;
}

const ComPtr<ID3D12RootSignature>& Shader::GetOrCreateRootSignature(const ComPtr<ID3D12Device14>& device)
{
    IE_Assert(device != nullptr);
    IE_Assert(m_Valid && m_Blob && m_Blob->GetBufferSize() > 0);

    if (!m_CachedRootSig || m_CachedRootSigDevice != device.Get())
    {
        IE_Check(device->CreateRootSignature(0, m_Blob->GetBufferPointer(), m_Blob->GetBufferSize(), IID_PPV_ARGS(&m_CachedRootSig)));
        m_CachedRootSigDevice = device.Get();
    }

    return m_CachedRootSig;
}

bool Shader::IsValid() const
{
    return m_Valid;
}

const String& Shader::GetErrorLog() const
{
    return m_ErrorLog;
}
