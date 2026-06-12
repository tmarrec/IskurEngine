// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/ui/ImGuiTextureDebug.h"

#include "common/MathUtils.h"
#include "renderer/ui/ImGuiBackend.h"

#include <imgui.h>

void ImGui_DrawTextureDebug(const ImGui_RenderParams& params, const ImGuiViewport& viewport, const f32 toolbarHeight)
{
    Vector<const char*> labels;
    Vector<ID3D12Resource*> textures;
    auto addTexture = [&](const char* name, ID3D12Resource* resource) {
        if (resource)
        {
            labels.push_back(name);
            textures.push_back(resource);
        }
    };
    addTexture("Albedo", params.gbufferAlbedo);
    addTexture("Shading Normal / Roughness", params.gbufferNormal);
    addTexture("Geometric Normal", params.gbufferNormalGeo);
    addTexture("Metallic", params.gbufferMaterial);
    addTexture("Motion Vectors", params.gbufferMotion);
    addTexture("Ambient Occlusion", params.gbufferAO);
    addTexture("Emissive", params.gbufferEmissive);
    addTexture("Scene Depth", params.depth);
    addTexture("Path-Traced Lighting", params.pathTrace);
    addTexture("DLSS RR Diffuse Albedo Guide", params.dlssRRDiffuseAlbedoGuide);
    addTexture("DLSS RR Specular Albedo Guide", params.dlssRRSpecularAlbedoGuide);
    addTexture("DLSS RR Normal Roughness Guide", params.dlssRRNormalRoughnessGuide);
    addTexture("DLSS RR Specular Hit Distance Guide", params.dlssRRSpecularHitDistanceGuide);
    addTexture("DLSS RR Output", params.dlssRROutput);
    if (labels.empty())
    {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(viewport.Pos.x, viewport.Pos.y + toolbarHeight), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(viewport.Size.x, IE_Max(0.0f, viewport.Size.y - toolbarHeight)), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(1.0f);
    ImGui::Begin("##RenderTargets", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);

    static i32 selected = 0;
    if (selected < 0 || selected >= static_cast<i32>(labels.size()))
    {
        selected = 0;
    }

    if (ImGui::BeginCombo("Debug Texture", labels[static_cast<size_t>(selected)], ImGuiComboFlags_HeightLargest))
    {
        for (i32 i = 0; i < static_cast<i32>(labels.size()); ++i)
        {
            const bool isSelected = i == selected;
            if (ImGui::Selectable(labels[static_cast<size_t>(i)], isSelected))
            {
                selected = i;
            }
            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ID3D12Resource* resource = textures[static_cast<size_t>(selected)];
    const D3D12_GPU_DESCRIPTOR_HANDLE textureSrv = ImGuiBackend::GetDebugTextureSrv(params.cmd, resource);
    const f32 availableWidth = ImGui::GetContentRegionAvail().x;
    const D3D12_RESOURCE_DESC textureDesc = resource->GetDesc();
    const f32 aspect = textureDesc.Width > 0 && textureDesc.Height > 0 ? static_cast<f32>(textureDesc.Height) / static_cast<f32>(textureDesc.Width) : 1.0f;
    constexpr f32 previewScale = 0.91f;
    const ImVec2 previewSize(availableWidth * previewScale, availableWidth * previewScale * aspect);

    if (textureSrv.ptr)
    {
        ImGui::Image(textureSrv.ptr, previewSize);
    }
    else
    {
        ImGui::TextUnformatted("No descriptor available");
    }

    ImGui::End();
}
