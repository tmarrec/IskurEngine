// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/SceneUtils.h"

#include "common/IskurPackFormat.h"
#include "common/ScenePathUtils.h"
#include "common/StringUtils.h"

#include <fstream>

namespace SceneUtils
{
namespace
{
namespace fs = std::filesystem;

bool TryReadPackVersion(const fs::path& packPath, u32& outVersion)
{
    outVersion = 0;

    std::ifstream file(packPath, std::ios::binary);
    if (!file.is_open())
    {
        return false;
    }

    IEPack::PackHeader header;
    file.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!file || file.gcount() != static_cast<std::streamsize>(sizeof(header)))
    {
        return false;
    }

    if (!IEPack::HasPackMagic(header.magic))
    {
        return false;
    }

    outVersion = header.version;
    return true;
}
} // namespace

Vector<SceneListEntry> EnumerateAvailableScenes()
{
    const fs::path baseDir = fs::path("data") / "scenes";
    Vector<SceneListEntry> scenes;

    if (!fs::exists(baseDir) || !fs::is_directory(baseDir))
    {
        return scenes;
    }
    for (const fs::directory_entry& de : fs::directory_iterator(baseDir))
    {
        if (!de.is_regular_file())
        {
            continue;
        }

        const fs::path p = de.path();
        if (!EqualsIgnoreCaseAscii(p.extension().string(), IEPack::PACK_FILE_EXTENSION))
        {
            continue;
        }

        SceneListEntry scene;
        scene.name = p.stem().string();
        if (!TryReadPackVersion(p, scene.packVersion))
        {
            continue;
        }
        scene.outOfDate = scene.packVersion != IEPack::PACK_VERSION_LATEST;
        scenes.push_back(std::move(scene));
    }

    std::sort(scenes.begin(), scenes.end(), [](const SceneListEntry& a, const SceneListEntry& b) { return ToLowerAscii(a.name) < ToLowerAscii(b.name); });
    return scenes;
}

String ResolveSceneNameFromList(const String& sceneArg, const Vector<SceneListEntry>& availableScenes)
{
    const String stem = ScenePathUtils::SceneStemFromArg(sceneArg);
    for (const SceneListEntry& scene : availableScenes)
    {
        if (EqualsIgnoreCaseAscii(scene.name, stem))
        {
            return scene.name;
        }
    }
    return stem;
}

const SceneListEntry* FindSceneInList(const String& sceneArg, const Vector<SceneListEntry>& availableScenes)
{
    const String stem = ScenePathUtils::SceneStemFromArg(sceneArg);
    for (const SceneListEntry& scene : availableScenes)
    {
        if (EqualsIgnoreCaseAscii(scene.name, stem))
        {
            return &scene;
        }
    }

    return nullptr;
}

std::filesystem::path ResolveScenePackPath(const String& sceneArg)
{
    const fs::path baseDir = fs::path("data") / "scenes";
    const String stem = ScenePathUtils::SceneStemFromArg(sceneArg);
    const fs::path direct = baseDir / (stem + IEPack::PACK_FILE_EXTENSION);
    if (fs::exists(direct) && fs::is_regular_file(direct))
    {
        return direct;
    }

    if (!fs::exists(baseDir) || !fs::is_directory(baseDir))
    {
        return direct;
    }

    const String stemLower = ToLowerAscii(stem);
    for (const fs::directory_entry& de : fs::directory_iterator(baseDir))
    {
        if (!de.is_regular_file())
        {
            continue;
        }

        const fs::path p = de.path();
        if (!EqualsIgnoreCaseAscii(p.extension().string(), IEPack::PACK_FILE_EXTENSION))
        {
            continue;
        }

        if (EqualsIgnoreCaseAscii(p.stem().string(), stemLower))
        {
            return p;
        }
    }

    return direct;
}
} // namespace SceneUtils
