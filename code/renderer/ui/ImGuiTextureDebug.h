// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "renderer/ui/ImGui.h"

struct ImGuiViewport;

void ImGui_DrawTextureDebug(const ImGui_RenderParams& params, const ImGuiViewport& viewport, f32 toolbarHeight);
