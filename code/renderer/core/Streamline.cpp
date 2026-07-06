// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/core/Streamline.h"

#include <sl_helpers.h>

#include "common/CommandLineArguments.h"

namespace
{
u32 g_PCLStatsWindowMessage = 0;
bool g_DLSSGAvailable = false;
bool g_Enabled = true;
bool g_Initialized = false;

bool IsNsightMode()
{
    return GetCommandLineArguments().nsight;
}

bool AreLatencyFeaturesEnabled()
{
    return g_Enabled;
}

String NormalizeStreamlineLogMessage(const char* msg)
{
    String message = msg ? msg : "";

    while (!message.empty() && (message.back() == '\n' || message.back() == '\r'))
    {
        message.pop_back();
    }

    size_t first = 0;
    while (first < message.size() && (message[first] == ' ' || message[first] == '\t'))
    {
        ++first;
    }

    if (first < message.size() && message[first] == '[')
    {
        const size_t firstClose = message.find(']', first + 1);
        if (firstClose != String::npos && firstClose + 1 < message.size() && message[firstClose + 1] == '[')
        {
            const size_t secondOpen = firstClose + 1;
            const size_t secondClose = message.find(']', secondOpen + 1);
            if (secondClose != String::npos)
            {
                const String secondToken = message.substr(secondOpen + 1, secondClose - secondOpen - 1);
                if (secondToken == "streamline")
                {
                    size_t pos = first;
                    while (pos < message.size() && message[pos] == '[')
                    {
                        const size_t close = message.find(']', pos + 1);
                        if (close == String::npos)
                        {
                            break;
                        }
                        pos = close + 1;
                    }
                    while (pos < message.size() && (message[pos] == ' ' || message[pos] == '\t'))
                    {
                        ++pos;
                    }
                    message.erase(0, pos);
                }
            }
        }
    }

    return message;
}

sl::FrameToken& GetFrameToken(const u32 frameIndex)
{
    sl::FrameToken* frame = nullptr;
    const u32 streamlineFrameIndex = frameIndex;
    Streamline::CheckResult(slGetNewFrameToken(frame, &streamlineFrameIndex));
    IE_Assert(frame != nullptr);
    return *frame;
}

void VerifyFeatureSupport(const sl::Feature feature, const LUID& adapterLuid, const char* featureName)
{
    sl::AdapterInfo adapterInfo{};
    adapterInfo.deviceLUID = reinterpret_cast<u8*>(const_cast<LUID*>(&adapterLuid));
    adapterInfo.deviceLUIDSizeInBytes = sizeof(adapterLuid);

    const sl::Result result = slIsFeatureSupported(feature, adapterInfo);
    if (result != sl::Result::eOk)
    {
        IE_LogFatal("{} is mandatory but unavailable: {}", featureName, sl::getResultAsStr(result));
        IE_Assert(false);
    }
}

} // namespace

void Streamline::CheckResult(const sl::Result result)
{
    if (result != sl::Result::eOk)
    {
        IE_LogError("Streamline call failed: {}", sl::getResultAsStr(result));
        IE_Assert(false);
    }
}

void Streamline::Init()
{
    const CommandLineArguments& args = GetCommandLineArguments();
    g_Enabled = true;
    g_DLSSGAvailable = false;
    g_PCLStatsWindowMessage = 0;

    sl::Preferences pref{};
    pref.showConsole = false;
    pref.logLevel = sl::LogLevel::eDefault;
    pref.logMessageCallback = [](sl::LogType type, const char* msg) {
        const String message = NormalizeStreamlineLogMessage(msg);
        const String taggedMessage = message.empty() ? "[SL]" : std::format("[SL] {}", message);
        switch (type)
        {
        case sl::LogType::eInfo:
            IE_LogInfo("{}", taggedMessage);
            break;
        case sl::LogType::eWarn:
            IE_LogWarn("{}", taggedMessage);
            break;
        case sl::LogType::eError:
            IE_LogError("{}", taggedMessage);
            break;
        default:
            IE_LogDebug("{}", taggedMessage);
            break;
        }
    };

    // Keep Streamline setup explicit and prefer the DXGI proxy path for
    // compatibility with other injected overlays/tools.
    pref.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseFrameBasedResourceTagging | sl::PreferenceFlags::eUseDXGIFactoryProxy;
    pref.engine = sl::EngineType::eCustom;
    pref.engineVersion = "IskurEngine";
    pref.projectId = "211d89ab-9b6e-4e94-86e7-d2f238cb5cd8";
    pref.renderAPI = sl::RenderAPI::eD3D12;

    static const sl::Feature features[] = {sl::kFeatureDLSS, sl::kFeatureDLSS_RR, sl::kFeatureDLSS_G, sl::kFeatureReflex};
    static const sl::Feature nsightFeatures[] = {sl::kFeatureDLSS, sl::kFeatureDLSS_RR, sl::kFeaturePCL, sl::kFeatureReflex};
    pref.featuresToLoad = args.nsight ? nsightFeatures : features;
    pref.numFeaturesToLoad = args.nsight ? static_cast<u32>(std::size(nsightFeatures)) : static_cast<u32>(std::size(features));

    CheckResult(slInit(pref, sl::kSDKVersion));
    g_Initialized = true;

    if (args.nsight)
    {
        IE_LogWarn("Nsight mode enabled: Streamline DLSS Ray Reconstruction, Reflex, and PCL enabled; DLSS Frame Generation disabled.");
    }
}

bool Streamline::IsEnabled()
{
    return g_Enabled;
}

void Streamline::VerifyPCLSupport(const LUID& adapterLuid)
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    VerifyFeatureSupport(sl::kFeaturePCL, adapterLuid, "PCL");
}

void Streamline::VerifyReflexSupport(const LUID& adapterLuid)
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    VerifyFeatureSupport(sl::kFeatureReflex, adapterLuid, "Reflex");
}

void Streamline::VerifyDLSSSupport(const LUID& adapterLuid)
{
    if (!g_Enabled)
    {
        return;
    }

    VerifyFeatureSupport(sl::kFeatureDLSS, adapterLuid, "DLSS");
    VerifyFeatureSupport(sl::kFeatureDLSS_RR, adapterLuid, "DLSS Ray Reconstruction");
}

void Streamline::VerifyDLSSGSupport(const LUID& adapterLuid)
{
    if (!g_Enabled || IsNsightMode())
    {
        g_DLSSGAvailable = false;
        return;
    }

    VerifyFeatureSupport(sl::kFeatureDLSS_G, adapterLuid, "DLSS Frame Generation");
    g_DLSSGAvailable = true;
}

bool Streamline::IsDLSSGAvailable()
{
    return g_Enabled && g_DLSSGAvailable;
}

void Streamline::InitPCLForCurrentThread(const u32 threadId)
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    sl::PCLOptions options{};
    options.virtualKey = sl::PCLHotKey::eUsePingMessage;
    options.idThread = threadId;
    CheckResult(slPCLSetOptions(options));

    sl::PCLState state;
    CheckResult(slPCLGetState(state));
    IE_Assert(state.statsWindowMessage != 0u);

    g_PCLStatsWindowMessage = state.statsWindowMessage;
}

void Streamline::VerifyReflexLowLatencyAvailable()
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    sl::ReflexState state;
    CheckResult(slReflexGetState(state));
    if (!state.lowLatencyAvailable)
    {
        IE_LogError("Reflex low latency is not available on the selected adapter.");
        IE_Assert(false);
    }
}

void Streamline::ApplyReflexOptions()
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    sl::ReflexOptions options{};
    options.mode = sl::ReflexMode::eLowLatency;
    CheckResult(slReflexSetOptions(options));
}

u32 Streamline::GetPCLStatsWindowMessage()
{
    if (!AreLatencyFeaturesEnabled())
    {
        return 0;
    }

    IE_Assert(g_PCLStatsWindowMessage != 0u);
    return g_PCLStatsWindowMessage;
}

void Streamline::SetPCLMarker(const sl::PCLMarker marker, const u32 frameIndex)
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    IE_Assert(g_PCLStatsWindowMessage != 0u);
    CheckResult(slPCLSetMarker(marker, GetFrameToken(frameIndex)));
}

void Streamline::SleepReflex(const u32 frameIndex)
{
    if (!AreLatencyFeaturesEnabled())
    {
        return;
    }

    CheckResult(slReflexSleep(GetFrameToken(frameIndex)));
}

void Streamline::SetD3DDevice(ID3D12Device* device)
{
    if (!g_Enabled)
    {
        return;
    }

    CheckResult(slSetD3DDevice(device));
}

void Streamline::Shutdown()
{
    g_PCLStatsWindowMessage = 0;
    g_DLSSGAvailable = false;
    if (g_Initialized)
    {
        slShutdown();
        g_Initialized = false;
    }
}
