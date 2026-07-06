// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/ui/ImGui.h"
#include "renderer/ui/ImGuiBackend.h"
#include "renderer/ui/ImGuiStats.h"
#include "renderer/ui/ImGuiTextureDebug.h"

#include "common/IskurPackFormat.h"
#include "common/MathUtils.h"
#include "common/StringUtils.h"
#include "renderer/Renderer.h"
#include "renderer/scene/SceneLibrary.h"
#include "renderer/scene/SceneResources.h"
#include "renderer/scene/SceneUtils.h"
#include "window/Window.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <imgui.h>

namespace
{
f32 HorizontalFovFromVerticalDegrees(f32 verticalFovDeg, f32 aspectRatio)
{
    const f32 clampedAspect = IE_Max(aspectRatio, 1e-4f);
    const f32 verticalFovRad = IE_ToRadians(verticalFovDeg);
    const f32 horizontalFovRad = 2.0f * std::atan(std::tan(verticalFovRad * 0.5f) * clampedAspect);
    return IE_ToDegrees(horizontalFovRad);
}

f32 VerticalFovFromHorizontalDegrees(f32 horizontalFovDeg, f32 aspectRatio)
{
    const f32 clampedAspect = IE_Max(aspectRatio, 1e-4f);
    const f32 horizontalFovRad = IE_ToRadians(horizontalFovDeg);
    const f32 verticalFovRad = 2.0f * std::atan(std::tan(horizontalFovRad * 0.5f) / clampedAspect);
    return IE_ToDegrees(verticalFovRad);
}

bool IsShowcaseScene(const String& sceneName)
{
    return EqualsIgnoreCaseAscii(sceneName, "Bistro") || EqualsIgnoreCaseAscii(sceneName, "San-Miguel") || EqualsIgnoreCaseAscii(sceneName, "Sponza");
}

String FormatSceneFileSize(const String& sceneName)
{
    namespace fs = std::filesystem;

    std::error_code ec;
    const fs::path packPath = SceneUtils::ResolveScenePackPath(sceneName);
    const uintmax_t sizeBytes = fs::file_size(packPath, ec);
    if (ec)
    {
        return "?";
    }

    char buffer[32];
    if (sizeBytes < 1024ull)
    {
        std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(sizeBytes));
    }
    else if (sizeBytes < 1024ull * 1024ull)
    {
        std::snprintf(buffer, sizeof(buffer), "%.1f KB", static_cast<f64>(sizeBytes) / 1024.0);
    }
    else if (sizeBytes < 1024ull * 1024ull * 1024ull)
    {
        std::snprintf(buffer, sizeof(buffer), "%.1f MB", static_cast<f64>(sizeBytes) / (1024.0 * 1024.0));
    }
    else
    {
        std::snprintf(buffer, sizeof(buffer), "%.2f GB", static_cast<f64>(sizeBytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buffer;
}

constexpr ImVec4 kOutOfDateSceneColor = ImVec4(0.95f, 0.26f, 0.26f, 1.0f);

} // namespace

void ImGui_Init(const ImGui_InitParams& p)
{
    ImGuiBackend::Initialize(p);
}

void ImGui_Shutdown()
{
    ImGuiBackend::Shutdown();
}

void ImGui_ResetDebugTextureCache()
{
    ImGuiBackend::ResetDebugTextureCache();
}

void ImGui_Render(const ImGui_RenderParams& p)
{
    ImGuiBackend::NewFrame();

    IE_Assert(p.renderer != nullptr);
    IE_Assert(p.window != nullptr);
    IE_Assert(p.sceneLibrary != nullptr);
    IE_Assert(p.sceneResources != nullptr);
    IE_Assert(p.environments != nullptr);

    Renderer& renderer = *p.renderer;
    Window& window = *p.window;
    SceneLibrary& sceneLibrary = *p.sceneLibrary;
    SceneResources& sceneResources = *p.sceneResources;
    Environments& environments = *p.environments;

    const f64 displayedFrameTimeMs = p.frame.frameTimeMs;
    const f32 engineFps = (displayedFrameTimeMs > 0.0) ? static_cast<f32>(1000.0 / displayedFrameTimeMs) : 0.0f;
    const u32 fgPresentedFrames = p.frameGenerationPresentedFrames;
    const f32 displayedFps = engineFps * static_cast<f32>(fgPresentedFrames);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    constexpr f32 topToolbarHeight = 42.0f;
    static bool showStatsWindow = true;
    static bool showViewWindow = false;
    static bool showEnvironmentWindow = false;
    static bool showRayTracingWindow = false;
    static bool showTonemapWindow = false;
    static bool showDebugWindow = false;

    if (showStatsWindow)
    {
        ImGui_DrawStats(p, *vp, topToolbarHeight);
    }

    static bool showRenderTargets = false;

    const String& currentScene = sceneLibrary.GetCurrentSceneFile();
    static i32 selectedScene = 0;
    static String syncedCurrentScene;

    const Vector<SceneUtils::SceneListEntry>& scenes = sceneLibrary.GetAvailableScenes();
    if (!scenes.empty())
    {
        if (selectedScene < 0 || selectedScene >= static_cast<i32>(scenes.size()))
        {
            selectedScene = 0;
        }

        auto findFirstLoadableSceneIndex = [&]() -> i32 {
            for (i32 i = 0; i < static_cast<i32>(scenes.size()); ++i)
            {
                if (!scenes[static_cast<size_t>(i)].outOfDate)
                {
                    return i;
                }
            }
            return 0;
        };

        auto syncSceneSelection = [&](const String& sceneName) {
            for (i32 i = 0; i < static_cast<i32>(scenes.size()); ++i)
            {
                if (scenes[static_cast<size_t>(i)].name == sceneName)
                {
                    selectedScene = i;
                    break;
                }
            }
        };

        if (syncedCurrentScene != currentScene)
        {
            syncSceneSelection(currentScene);
            syncedCurrentScene = currentScene;
        }

        if (scenes[static_cast<size_t>(selectedScene)].outOfDate)
        {
            selectedScene = findFirstLoadableSceneIndex();
        }
    }

    ImGui::SetNextWindowPos(vp->Pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, topToolbarHeight), ImGuiCond_Always);
    ImGuiWindowFlags toolbarFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                                    ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoTitleBar;
    ImGui::Begin("##TopToolbar", nullptr, toolbarFlags);
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 1.0f);

        auto drawToolbarToggle = [&](const char* label, bool& enabled) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(enabled ? ImGuiCol_ButtonActive : ImGuiCol_Button));
            if (ImGui::Button(label))
            {
                enabled = !enabled;
            }
            ImGui::PopStyleColor();
        };
        auto setExclusiveRightPanel = [&](bool& enabled) {
            const bool shouldEnable = !enabled;
            showViewWindow = false;
            showEnvironmentWindow = false;
            showRayTracingWindow = false;
            showTonemapWindow = false;
            showDebugWindow = false;
            showRenderTargets = false;
            enabled = shouldEnable;
        };
        auto drawExclusiveToolbarToggle = [&](const char* label, bool& enabled) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(enabled ? ImGuiCol_ButtonActive : ImGuiCol_Button));
            if (ImGui::Button(label))
            {
                setExclusiveRightPanel(enabled);
            }
            ImGui::PopStyleColor();
        };

        drawToolbarToggle("Stats", showStatsWindow);
        ImGui::SameLine();

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Scene");
        ImGui::SameLine();

        if (!scenes.empty())
        {
            const char* preview = scenes[static_cast<size_t>(selectedScene)].name.c_str();
            ImGui::SetNextItemWidth(360.0f);
            if (ImGui::BeginCombo("##SceneToolbar", preview, ImGuiComboFlags_HeightLargest))
            {
                Vector<i32> showcaseSceneIndices;
                Vector<i32> testingSceneIndices;
                showcaseSceneIndices.reserve(scenes.size());
                testingSceneIndices.reserve(scenes.size());
                bool sceneSelectionChanged = false;

                for (i32 i = 0; i < static_cast<i32>(scenes.size()); ++i)
                {
                    const String& sceneName = scenes[static_cast<size_t>(i)].name;
                    if (IsShowcaseScene(sceneName))
                    {
                        showcaseSceneIndices.push_back(i);
                    }
                    else
                    {
                        testingSceneIndices.push_back(i);
                    }
                }

                auto drawSceneSection = [&](const char* title, const Vector<i32>& sceneIndices) {
                    if (sceneIndices.empty())
                    {
                        return;
                    }

                    ImGui::SeparatorText(title);
                    for (i32 sceneIndex : sceneIndices)
                    {
                        const SceneUtils::SceneListEntry& scene = scenes[static_cast<size_t>(sceneIndex)];
                        const String& sceneName = scene.name;
                        const String sceneSizeLabel = FormatSceneFileSize(sceneName);
                        const char* statusLabel = scene.outOfDate ? "Incompatible" : nullptr;
                        const bool selected = (sceneIndex == selectedScene);
                        ImGui::PushID(sceneIndex);
                        if (scene.outOfDate)
                        {
                            ImGui::PushStyleColor(ImGuiCol_Text, kOutOfDateSceneColor);
                        }

                        const ImGuiSelectableFlags selectableFlags = scene.outOfDate ? ImGuiSelectableFlags_Disabled : ImGuiSelectableFlags_None;
                        if (ImGui::Selectable(sceneName.c_str(), selected, selectableFlags) && !selected)
                        {
                            selectedScene = sceneIndex;
                            sceneSelectionChanged = true;
                        }

                        const ImVec2 itemMax = ImGui::GetItemRectMax();
                        const ImVec2 framePadding = ImGui::GetStyle().FramePadding;
                        const f32 sizeTextWidth = ImGui::CalcTextSize(sceneSizeLabel.c_str()).x;
                        const f32 statusTextWidth = statusLabel != nullptr ? ImGui::CalcTextSize(statusLabel).x : 0.0f;
                        const f32 sizeRight = itemMax.x - framePadding.x;
                        const f32 sizeLeft = sizeRight - sizeTextWidth;
                        const f32 textY = ImGui::GetItemRectMin().y + framePadding.y;

                        ImDrawList* drawList = ImGui::GetWindowDrawList();
                        const ImU32 sizeColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
                        drawList->AddText(ImVec2(sizeLeft, textY), sizeColor, sceneSizeLabel.c_str());

                        if (statusLabel != nullptr)
                        {
                            const f32 statusLeft = sizeLeft - framePadding.x - statusTextWidth;
                            drawList->AddText(ImVec2(statusLeft, textY), ImGui::GetColorU32(kOutOfDateSceneColor), statusLabel);

                            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            {
                                ImGui::SetTooltip("Scene pack version %u is incompatible with this engine. This engine expects .ikp version %u. Repack it with a compatible scene packer.",
                                                  scene.packVersion, IEPack::PACK_VERSION_LATEST);
                            }
                        }

                        if (selected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }

                        if (scene.outOfDate)
                        {
                            ImGui::PopStyleColor();
                        }
                        ImGui::PopID();
                    }
                };

                drawSceneSection("Showcase", showcaseSceneIndices);
                drawSceneSection("Testing", testingSceneIndices);
                ImGui::EndCombo();

                if (sceneSelectionChanged)
                {
                    renderer.RequestSceneSwitch(scenes[static_cast<size_t>(selectedScene)].name);
                }
            }
        }

        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Environment Preset");
        ImGui::SameLine();

        const Vector<String>& environmentNames = environments.GetEnvironmentNames();
        if (!environmentNames.empty())
        {
            i32 currentEnvironmentIndex = environments.GetCurrentEnvironmentIndex();
            if (currentEnvironmentIndex < 0 || currentEnvironmentIndex >= static_cast<i32>(environmentNames.size()))
            {
                currentEnvironmentIndex = 0;
            }

            ImGui::SetNextItemWidth(240.0f);
            const char* preview = environmentNames[static_cast<size_t>(currentEnvironmentIndex)].c_str();
            if (ImGui::BeginCombo("##EnvironmentToolbar", preview, ImGuiComboFlags_HeightLargest))
            {
                for (i32 i = 0; i < static_cast<i32>(environmentNames.size()); ++i)
                {
                    const bool isSelected = (i == currentEnvironmentIndex);
                    const String& environmentName = environmentNames[static_cast<size_t>(i)];
                    if (ImGui::Selectable(environmentName.c_str(), isSelected) && !isSelected)
                    {
                        currentEnvironmentIndex = i;
                        environments.SetCurrentEnvironmentIndex(currentEnvironmentIndex);
                    }
                    if (isSelected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        }
        else
        {
            ImGui::TextDisabled("No environment presets available");
        }

        if (scenes.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("No scenes found in data/scenes");
        }

        ImGui::SameLine();
        if (ImGui::Button("Reload Shaders"))
        {
            renderer.RequestShaderReload();
        }
        if (!g_Stats.shadersCompilationSuccess)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "Shader Reload Failed");
        }

        const ImGuiStyle& style = ImGui::GetStyle();
        auto toggleButtonWidth = [&](const char* label) { return ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f; };
        const f32 viewButtonWidth = toggleButtonWidth("View");
        const f32 environmentButtonWidth = toggleButtonWidth("Environment");
        const f32 rayTracingButtonWidth = toggleButtonWidth("Ray Tracing");
        const f32 tonemapButtonWidth = toggleButtonWidth("Tone Mapping");
        const f32 debugButtonWidth = toggleButtonWidth("Debug");
        const f32 renderTargetsWidth = toggleButtonWidth("Texture Debug");
        const f32 buttonSpacing = ImGui::GetStyle().ItemSpacing.x;
        char toolbarStats[160];
        std::snprintf(toolbarStats, sizeof(toolbarStats), "FPS %.1f | Position %.1f %.1f %.1f | Yaw %.1f | Pitch %.1f", displayedFps, p.frame.cameraPos[0], p.frame.cameraPos[1], p.frame.cameraPos[2],
                      p.frame.cameraYaw, p.frame.cameraPitch);
        const f32 toolbarStatsWidth = ImGui::CalcTextSize(toolbarStats).x;
        const f32 buttonBlockWidth = viewButtonWidth + environmentButtonWidth + rayTracingButtonWidth + tonemapButtonWidth + debugButtonWidth + renderTargetsWidth + buttonSpacing * 5.0f;
        const f32 toolbarStatsX = ImGui::GetWindowContentRegionMax().x - (buttonBlockWidth + buttonSpacing + toolbarStatsWidth);
        if (toolbarStatsX > ImGui::GetCursorPosX())
        {
            ImGui::SameLine(toolbarStatsX);
        }
        else
        {
            ImGui::SameLine();
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(toolbarStats);
        ImGui::SameLine();

        drawExclusiveToolbarToggle("View", showViewWindow);
        ImGui::SameLine();
        drawExclusiveToolbarToggle("Environment", showEnvironmentWindow);
        ImGui::SameLine();
        drawExclusiveToolbarToggle("Ray Tracing", showRayTracingWindow);
        ImGui::SameLine();
        drawExclusiveToolbarToggle("Tone Mapping", showTonemapWindow);
        ImGui::SameLine();
        drawExclusiveToolbarToggle("Debug", showDebugWindow);
        ImGui::SameLine();
        drawExclusiveToolbarToggle("Texture Debug", showRenderTargets);
    }
    ImGui::End();

    ImGuiWindowFlags panelWindowFlags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar;
    const f32 pinnedPanelTop = vp->Pos.y + topToolbarHeight;
    const f32 pinnedPanelRight = vp->Pos.x + vp->Size.x;
    const f32 pinnedPanelMaxHeight = IE_Max(240.0f, vp->Size.y - topToolbarHeight);
    auto setPinnedPanelLayout = [&](f32 maxWidth, const char* widthHint, f32 widgetWidth) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const f32 labelWidth = (widthHint && widthHint[0]) ? (ImGui::CalcTextSize(widthHint).x + style.FramePadding.x * 2.0f) : 0.0f;
        const f32 contentWidth = IE_Min(maxWidth, labelWidth + widgetWidth + style.CellPadding.x * 4.0f);
        ImGui::SetNextWindowPos(ImVec2(pinnedPanelRight, pinnedPanelTop), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(maxWidth, pinnedPanelMaxHeight));
        ImGui::SetNextWindowContentSize(ImVec2(contentWidth, 0.0f));
    };
    auto beginSettingsTable = [&](const char* id, const char* widthHint, f32 widgetWidth) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const f32 labelWidth = (widthHint && widthHint[0]) ? (ImGui::CalcTextSize(widthHint).x + style.FramePadding.x * 2.0f) : 0.0f;
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit))
        {
            return false;
        }
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, widgetWidth);
        return true;
    };
    auto settingsRow = [&](const char* label, auto&& widgetFn) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        return widgetFn();
    };

    if (showViewWindow)
    {
        setPinnedPanelLayout(520.0f, "Frustum Culling Horizontal FOV", 220.0f);
        ImGui::Begin("##View", nullptr, panelWindowFlags);

        ImGui::SeparatorText("Camera");
        const f32 aspectRatio = IE_Max(window.GetAspectRatio(), 1e-4f);
        f32 horizontalFov = HorizontalFovFromVerticalDegrees(g_Settings.cameraFov, aspectRatio);
        if (beginSettingsTable("##ViewCameraTbl", "Frustum Culling Horizontal FOV", 220.0f))
        {
            if (settingsRow("Horizontal FOV", [&] { return ImGui::SliderFloat("##ViewHorizontalFov", &horizontalFov, 10.0f, 120.0f); }))
            {
                g_Settings.cameraFov = VerticalFovFromHorizontalDegrees(horizontalFov, aspectRatio);
            }
            f32 horizontalFrustumCullFov = HorizontalFovFromVerticalDegrees(g_Settings.cameraFrustumCullingFov, aspectRatio);
            if (settingsRow("Frustum Culling Horizontal FOV", [&] { return ImGui::SliderFloat("##ViewFrustumCullHorizontalFov", &horizontalFrustumCullFov, 10.0f, 120.0f); }))
            {
                g_Settings.cameraFrustumCullingFov = VerticalFovFromHorizontalDegrees(horizontalFrustumCullFov, aspectRatio);
            }
            settingsRow("CPU Frustum Culling", [&] { return ImGui::Checkbox("##ViewCpuFrustumCulling", &g_Settings.cpuFrustumCulling); });
            settingsRow("GPU Frustum Culling", [&] { return ImGui::Checkbox("##ViewGpuFrustumCulling", &g_Settings.gpuFrustumCulling); });
            settingsRow("GPU Backface Culling", [&] { return ImGui::Checkbox("##ViewGpuBackfaceCulling", &g_Settings.gpuBackfaceCulling); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Upscaling");
        const DLSS::Mode dlssModeValues[] = {
            DLSS::Mode::DLAA, DLSS::Mode::Quality, DLSS::Mode::Balanced, DLSS::Mode::Performance, DLSS::Mode::UltraPerformance,
        };
        const char* dlssModeLabels[] = {"DLAA", "Quality", "Balanced", "Performance", "Ultra Performance"};
        const bool frameGenerationEnabled = p.frameGenerationEnabled;
        const DLSS::Mode activeDLSSMode = p.dlssMode;
        i32 currentDLSSMode = 0;
        for (i32 i = 0; i < static_cast<i32>(IM_ARRAYSIZE(dlssModeValues)); ++i)
        {
            if (dlssModeValues[i] == activeDLSSMode)
            {
                currentDLSSMode = i;
                break;
            }
        }
        if (beginSettingsTable("##ViewUpscalingTbl", "DLSS Frame Generation", 220.0f))
        {
            if (settingsRow("DLSS Mode", [&] { return ImGui::Combo("##ViewDlssMode", &currentDLSSMode, dlssModeLabels, IM_ARRAYSIZE(dlssModeLabels)); }))
            {
                renderer.RequestDLSSMode(dlssModeValues[currentDLSSMode]);
            }
            bool currentFrameGenerationEnabled = frameGenerationEnabled;
            if (settingsRow("DLSS Frame Generation", [&] { return ImGui::Checkbox("##ViewDlssFrameGeneration", &currentFrameGenerationEnabled); }))
            {
                renderer.RequestFrameGenerationEnabled(currentFrameGenerationEnabled);
            }
            ImGui::EndTable();
        }
        ImGui::End();
    }

    if (showEnvironmentWindow)
    {
        setPinnedPanelLayout(700.0f, "Exposure Compensation (EV)", 240.0f);
        ImGui::Begin("##Environment", nullptr, panelWindowFlags);

        const i32 currentEnvironmentPresetIndex = environments.GetCurrentEnvironmentIndex();
        ImGui::BeginDisabled(currentEnvironmentPresetIndex < 0);
        if (ImGui::Button("Reload Preset Defaults"))
        {
            environments.SetCurrentEnvironmentIndex(currentEnvironmentPresetIndex);
        }
        ImGui::EndDisabled();
        if (currentEnvironmentPresetIndex >= 0)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("Preset: %s", environments.GetCurrentEnvironmentName().c_str());
        }

        ImGui::SeparatorText("Sun");
        if (beginSettingsTable("##EnvironmentSunTbl", "Exposure Compensation (EV)", 240.0f))
        {
            settingsRow("Azimuth", [&] { return ImGui::SliderAngle("##EnvironmentSunAzimuth", &g_Settings.sunAzimuth, 0.0f, 360.0f); });
            settingsRow("Elevation", [&] { return ImGui::SliderAngle("##EnvironmentSunElevation", &g_Settings.sunElevation, 180.0f, 360.0f); });
            settingsRow("Intensity", [&] { return ImGui::SliderFloat("##EnvironmentSunIntensity", &g_Settings.sunIntensity, 0.f, 10.f); });
            settingsRow("Shadow Minimum Visibility", [&] { return ImGui::SliderFloat("##EnvironmentShadowMinVisibility", &g_Settings.shadowMinVisibility, 0.0f, 0.1f, "%.3f"); });
            settingsRow("Specular Shadow Min Visibility", [&] { return ImGui::SliderFloat("##EnvironmentSpecularShadowMinVisibility", &g_Settings.specularShadowMinVisibility, 0.0f, 0.1f, "%.3f"); });
            settingsRow("Exposure Compensation (EV)", [&] { return ImGui::SliderFloat("##EnvironmentExposureCompensationEV", &g_Settings.toneMappingExposureCompensationEV, -4.0f, 4.0f, "%.2f"); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Sky Lighting");
        if (beginSettingsTable("##EnvironmentSkyLightingTbl", "Sky Intensity", 240.0f))
        {
            settingsRow("Sky Intensity", [&] { return ImGui::SliderFloat("##EnvironmentSkyIntensity", &g_Settings.skyIntensity, 0.f, 10.f); });
            ImGui::EndTable();
        }

        Environment& env = environments.GetCurrentEnvironment();
        Environment::SkySettings& sky = env.sky;

        ImGui::SeparatorText("Sun Disk");
        if (beginSettingsTable("##EnvironmentSunDiskTbl", "Disk Intensity Scale", 240.0f))
        {
            settingsRow("Sun Color", [&] { return ImGui::ColorEdit3("##EnvironmentSunColor", &sky.sunColor.x); });
            settingsRow("Disk Angle (Degrees)", [&] { return ImGui::SliderFloat("##EnvironmentSunDiskAngle", &sky.sunDiskAngleDeg, 0.001f, 8.0f, "%.3f"); });
            settingsRow("Disk Intensity Scale", [&] { return ImGui::SliderFloat("##EnvironmentSunDiskScale", &sky.sunDiskIntensityScale, 0.0f, 12.0f); });
            settingsRow("Glow Power", [&] { return ImGui::SliderFloat("##EnvironmentSunGlowPower", &sky.sunGlowPower, 4.0f, 128.0f); });
            settingsRow("Glow Intensity", [&] { return ImGui::SliderFloat("##EnvironmentSunGlowIntensity", &sky.sunGlowIntensity, 0.0f, 1.0f); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Atmosphere");
        Environment::SkySettings::AtmosphereSettings& atmosphere = sky.atmosphere;
        if (beginSettingsTable("##EnvironmentAtmosphereTbl", "Atmosphere Sun Intensity Scale", 240.0f))
        {
            settingsRow("Rayleigh Scattering", [&] { return ImGui::SliderFloat3("##EnvironmentAtmosphereRayleighScattering", &atmosphere.rayleighScattering.x, 0.0f, 0.08f, "%.4f"); });
            settingsRow("Rayleigh Scale Height (km)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereRayleighScaleHeight", &atmosphere.rayleighScaleHeightKm, 0.1f, 20.0f); });
            settingsRow("Mie Scattering", [&] { return ImGui::SliderFloat3("##EnvironmentAtmosphereMieScattering", &atmosphere.mieScattering.x, 0.0f, 0.08f, "%.4f"); });
            settingsRow("Mie Scale Height (km)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereMieScaleHeight", &atmosphere.mieScaleHeightKm, 0.05f, 8.0f); });
            settingsRow("Mie Anisotropy (g)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereMieG", &atmosphere.mieG, -0.98f, 0.98f); });
            settingsRow("Atmosphere Thickness (km)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereThickness", &atmosphere.atmosphereThicknessKm, 1.0f, 200.0f); });
            settingsRow("Atmosphere Sun Intensity Scale", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereSunScale", &atmosphere.sunIntensityScale, 0.0f, 8.0f); });
            settingsRow("Ozone Absorption", [&] { return ImGui::SliderFloat3("##EnvironmentAtmosphereOzoneAbsorption", &atmosphere.ozoneAbsorption.x, 0.0f, 0.01f, "%.5f"); });
            settingsRow("Ozone Layer Center (km)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereOzoneLayerCenter", &atmosphere.ozoneLayerCenterKm, 5.0f, 60.0f); });
            settingsRow("Ozone Layer Width (km)", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereOzoneLayerWidth", &atmosphere.ozoneLayerWidthKm, 1.0f, 30.0f); });
            settingsRow("Multi-Scattering Strength", [&] { return ImGui::SliderFloat("##EnvironmentAtmosphereMultiScattering", &atmosphere.multiScatteringStrength, 0.0f, 2.0f); });
            ImGui::EndTable();
        }
        ImGui::End();
    }

    if (showRayTracingWindow)
    {
        setPinnedPanelLayout(760.0f, "Use 2-State On Selected Rays", 240.0f);
        ImGui::Begin("##RayTracing", nullptr, panelWindowFlags);

        ImGui::SeparatorText("Path Tracing");
        if (beginSettingsTable("##RayTracingIndirectDiffuseTbl", "Secondary Sun Probability", 240.0f))
        {
            {
                const u32 minv = 1, maxv = 12;
                settingsRow("Path Trace SPP", [&] { return ImGui::SliderScalar("##RayTracingSpp", ImGuiDataType_U32, &g_Settings.rtPathTraceSpp, &minv, &maxv); });
            }
            {
                const u32 minv = 1, maxv = 16;
                settingsRow("Max Bounces", [&] { return ImGui::SliderScalar("##RayTracingMaxBounces", ImGuiDataType_U32, &g_Settings.rtMaxBounces, &minv, &maxv); });
            }
            settingsRow("Secondary Sun Probability", [&] { return ImGui::SliderFloat("##RayTracingSecondarySunProbability", &g_Settings.rtSecondaryDirectSunProbability, 0.0f, 1.0f, "%.2f"); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Shadows");
        if (beginSettingsTable("##RayTracingShadowsTbl", "Resolution", 240.0f))
        {
            settingsRow("Enabled", [&] { return ImGui::Checkbox("##RayTracingShadowsEnabled", &g_Settings.rtShadowsEnabled); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Opacity Micromaps");
        if (beginSettingsTable("##RayTracingOmmsTbl", "Use 2-State On Selected Rays", 240.0f))
        {
            if (settingsRow("Enabled", [&] { return ImGui::Checkbox("##RayTracingOmmsEnabled", &g_Settings.rtOmmsEnabled); }))
            {
                sceneResources.MarkInstancesDirty();
            }
            ImGui::BeginDisabled(!g_Settings.rtOmmsEnabled);
            settingsRow("Use 2-State On Selected Rays", [&] { return ImGui::Checkbox("##RayTracingUse2StateOmmRays", &g_Settings.rtUse2StateOmmRays); });
            ImGui::EndDisabled();
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Shader Execution Reordering");
        if (beginSettingsTable("##RayTracingSerTbl", "Enabled", 240.0f))
        {
            settingsRow("Enabled", [&] { return ImGui::Checkbox("##RayTracingSerEnabled", &g_Settings.rtSerEnabled); });
            ImGui::EndTable();
        }

        ImGui::End();
    }

    if (showTonemapWindow)
    {
        setPinnedPanelLayout(620.0f, "Bright Scene Adapt Time (s)", 220.0f);
        ImGui::Begin("##Tonemap", nullptr, panelWindowFlags);

        ImGui::SeparatorText("Tone Mapping");
        if (beginSettingsTable("##TonemapToneMappingTbl", "Saturation", 220.0f))
        {
            settingsRow("Contrast", [&] { return ImGui::SliderFloat("##TonemapContrast", &g_Settings.toneMappingContrast, 0.6f, 1.4f); });
            settingsRow("Saturation", [&] { return ImGui::SliderFloat("##TonemapSaturation", &g_Settings.toneMappingSaturation, 0.0f, 2.0f); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Bloom");
        if (beginSettingsTable("##TonemapBloomTbl", "Soft Knee", 220.0f))
        {
            settingsRow("Enabled", [&] { return ImGui::Checkbox("##TonemapBloomEnabled", &g_Settings.bloomEnabled); });
            settingsRow("Intensity", [&] { return ImGui::SliderFloat("##TonemapBloomIntensity", &g_Settings.bloomIntensity, 0.0f, 2.0f, "%.2f"); });
            settingsRow("Threshold", [&] { return ImGui::SliderFloat("##TonemapBloomThreshold", &g_Settings.bloomThreshold, 0.0f, 5.0f, "%.2f"); });
            settingsRow("Soft Knee", [&] { return ImGui::SliderFloat("##TonemapBloomSoftKnee", &g_Settings.bloomSoftKnee, 0.0f, 1.0f, "%.2f"); });
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Auto Exposure");
        if (beginSettingsTable("##TonemapAutoExposureTbl", "Bright Scene Adapt Time (s)", 220.0f))
        {
            settingsRow("Target Percentile", [&] { return ImGui::SliderFloat("##TonemapAutoExposureTargetPct", &g_Settings.autoExposureTargetPct, 0.0f, 1.0f, "%.2f"); });
            settingsRow("Low Reject Percentile", [&] { return ImGui::SliderFloat("##TonemapAutoExposureLowReject", &g_Settings.autoExposureLowReject, 0.0f, 0.2f, "%.2f"); });
            settingsRow("High Reject Percentile", [&] { return ImGui::SliderFloat("##TonemapAutoExposureHighReject", &g_Settings.autoExposureHighReject, 0.8f, 1.0f, "%.2f"); });
            settingsRow("Middle Gray (Key)", [&] { return ImGui::SliderFloat("##TonemapAutoExposureKey", &g_Settings.autoExposureKey, 0.05f, 0.50f, "%.2f"); });
            settingsRow("Minimum Log Luminance", [&] { return ImGui::SliderFloat("##TonemapAutoExposureMinLogLum", &g_Settings.autoExposureMinLogLum, -16.0f, 0.0f, "%.1f"); });
            settingsRow("Maximum Log Luminance", [&] { return ImGui::SliderFloat("##TonemapAutoExposureMaxLogLum", &g_Settings.autoExposureMaxLogLum, 0.0f, 16.0f, "%.1f"); });
            settingsRow("Bright Scene Adapt Time (s)", [&] { return ImGui::SliderFloat("##TonemapAutoExposureTauBright", &g_Settings.autoExposureTauBright, 0.05f, 0.5f, "%.2f"); });
            settingsRow("Dark Scene Adapt Time (s)", [&] { return ImGui::SliderFloat("##TonemapAutoExposureTauDark", &g_Settings.autoExposureTauDark, 0.5f, 6.0f, "%.2f"); });
            settingsRow("Minimum Exposure Clamp", [&] { return ImGui::SliderFloat("##TonemapAutoExposureClampMin", &g_Settings.autoExposureClampMin, 1.0f / 256.0f, 1.0f, "%.5f"); });
            settingsRow("Maximum Exposure Clamp", [&] { return ImGui::SliderFloat("##TonemapAutoExposureClampMax", &g_Settings.autoExposureClampMax, 1.0f, 256.0f, "%.1f"); });
            ImGui::EndTable();
        }
        ImGui::End();
    }

    if (showDebugWindow)
    {
        setPinnedPanelLayout(520.0f, "Instance Count (0 = All)", 220.0f);
        ImGui::Begin("##Debug", nullptr, panelWindowFlags);

        const char* lightingDebugLabels[] = {"None", "Surface Normals"};
        i32 lightingDebugMode = static_cast<i32>(g_Settings.lightingDebugMode);
        if (beginSettingsTable("##DebugTbl", "Instance Count (0 = All)", 220.0f))
        {
            settingsRow("Meshlet Debug Colors", [&] { return ImGui::Checkbox("##DebugMeshletColor", &g_Settings.debugMeshletColor); });
            if (settingsRow("Lighting Debug View", [&] { return ImGui::Combo("##DebugLightingMode", &lightingDebugMode, lightingDebugLabels, IM_ARRAYSIZE(lightingDebugLabels)); }))
            {
                g_Settings.lightingDebugMode = static_cast<u32>(lightingDebugMode);
            }
            settingsRow("Move Test Instances", [&] { return ImGui::Checkbox("##DebugMoveInstances", &g_Settings.testMoveInstances); });
            settingsRow("Motion Amplitude", [&] { return ImGui::SliderFloat("##DebugMoveAmplitude", &g_Settings.testMoveInstancesAmplitude, 0.0f, 5.0f, "%.2f"); });
            settingsRow("Motion Speed", [&] { return ImGui::SliderFloat("##DebugMoveSpeed", &g_Settings.testMoveInstancesSpeed, 0.0f, 5.0f, "%.2f"); });
            const u32 minv = 0, maxv = 1024;
            settingsRow("Instance Count (0 = All)", [&] { return ImGui::SliderScalar("##DebugMoveCount", ImGuiDataType_U32, &g_Settings.testMoveInstancesCount, &minv, &maxv); });
            ImGui::EndTable();
        }
        ImGui::End();
    }

    if (showRenderTargets)
    {
        ImGui_DrawTextureDebug(p, *vp, topToolbarHeight);
    }

    ImGuiBackend::Render(p.cmd, p.rtv);
}
