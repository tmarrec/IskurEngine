// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "IskurPackFormat.h"
#include "StringUtils.h"

namespace ScenePathUtils
{
inline String SceneStemFromArg(String sceneArg)
{
    const String lower = ToLowerAscii(sceneArg);

    if (sceneArg.size() >= 4 && lower.ends_with(".glb"))
    {
        return sceneArg.substr(0, sceneArg.size() - 4);
    }

    constexpr size_t packExtLen = sizeof(IEPack::PACK_FILE_EXTENSION) - 1;
    if (sceneArg.size() >= packExtLen && lower.ends_with(IEPack::PACK_FILE_EXTENSION))
    {
        return sceneArg.substr(0, sceneArg.size() - packExtLen);
    }

    return sceneArg;
}
} // namespace ScenePathUtils
