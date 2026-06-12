// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

#include <filesystem>

namespace SceneUtils
{
struct SceneListEntry
{
    String name;
    u32 packVersion = 0;
    bool outOfDate = false;
};

Vector<SceneListEntry> EnumerateAvailableScenes();
String ResolveSceneNameFromList(const String& sceneArg, const Vector<SceneListEntry>& availableScenes);
const SceneListEntry* FindSceneInList(const String& sceneArg, const Vector<SceneListEntry>& availableScenes);
std::filesystem::path ResolveScenePackPath(const String& sceneArg);
} // namespace SceneUtils
