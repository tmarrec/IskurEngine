// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/ui/ImGui.h"

namespace ImGuiBackend
{
void Initialize(const ImGui_InitParams& params);
void Shutdown();
void NewFrame();
void ResetDebugTextureCache();
D3D12_GPU_DESCRIPTOR_HANDLE GetDebugTextureSrv(ID3D12GraphicsCommandList* commandList, ID3D12Resource* resource);
void Render(ID3D12GraphicsCommandList* commandList, D3D12_CPU_DESCRIPTOR_HANDLE renderTarget);
} // namespace ImGuiBackend
