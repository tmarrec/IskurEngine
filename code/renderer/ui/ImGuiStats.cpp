// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/ui/ImGuiStats.h"

#include "renderer/core/RuntimeState.h"

#include <imgui.h>

namespace
{
void DrawTimingTable(const char* id, const char* passColumn, const char* valueColumn, const ImGui_TimingValue* timings, const u32 timingCount)
{
    if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchSame))
    {
        return;
    }

    ImGui::TableSetupColumn(passColumn);
    ImGui::TableSetupColumn(valueColumn, ImGuiTableColumnFlags_WidthFixed, 90.0f);
    ImGui::TableSetupColumn("% of Total", ImGuiTableColumnFlags_WidthFixed, 110.0f);
    ImGui::TableHeadersRow();

    f64 total = 0.0;
    for (u32 i = 0; i < timingCount; ++i)
    {
        total += timings[i].ms;
    }

    for (u32 i = 0; i < timingCount; ++i)
    {
        const ImGui_TimingValue& timing = timings[i];
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(timing.name);
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%.3f", static_cast<f32>(timing.ms));
        ImGui::TableSetColumnIndex(2);
        ImGui::Text("%.1f%%", total > 0.0 ? static_cast<f32>(timing.ms * 100.0 / total) : 0.0f);
    }

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted("Total");
    ImGui::TableSetColumnIndex(1);
    ImGui::Text("%.3f", static_cast<f32>(total));
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(total > 0.0 ? "100.0%" : "0.0%");
    ImGui::EndTable();
}
} // namespace

void ImGui_DrawStats(const ImGui_RenderParams& params, const ImGuiViewport& viewport, const f32 toolbarHeight)
{
    ImGui::SetNextWindowPos(ImVec2(viewport.Pos.x, viewport.Pos.y + toolbarHeight), ImGuiCond_Always);
    constexpr ImGuiWindowFlags windowFlags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    ImGui::Begin("##Stats", nullptr, windowFlags);

    f32 timingAverageWindowSec = g_Settings.timingAverageWindowMs * 0.001f;
    if (ImGui::SliderFloat("Timing Average Window (s)", &timingAverageWindowSec, 0.0f, 10.0f, "%.1f"))
    {
        g_Settings.timingAverageWindowMs = timingAverageWindowSec * 1000.0f;
    }

    ImGui::Text("%s %.3f", g_Settings.timingAverageWindowMs <= 0.0f ? "Frame Time (Raw, ms):" : "Frame Time (Average, ms):", static_cast<f32>(params.frame.frameTimeMs));
    ImGui::Text("DLSS FG Presented Frames: %u", params.frameGenerationPresentedFrames);

    const char* timingValueLabel = g_Settings.timingAverageWindowMs <= 0.0f ? "Raw (ms)" : "Average (ms)";
    DrawTimingTable("CpuTimingsTbl", "CPU Pass", timingValueLabel, params.cpuTimings, params.cpuTimingsCount);
    DrawTimingTable("GpuTimingsTbl", "GPU Pass", timingValueLabel, params.gpuTimings, params.gpuTimingsCount);

    const f32 culledPercent = g_Stats.cpuFrustumCullTotalInstances > 0 ? 100.0f * static_cast<f32>(g_Stats.cpuFrustumCullRasterCulled) / static_cast<f32>(g_Stats.cpuFrustumCullTotalInstances) : 0.0f;
    ImGui::Text("Raster Instances: %u submitted / %u total (%u culled, %.1f%%)", g_Stats.cpuFrustumCullRasterSubmitted, g_Stats.cpuFrustumCullTotalInstances, g_Stats.cpuFrustumCullRasterCulled,
                culledPercent);
    ImGui::End();
}
