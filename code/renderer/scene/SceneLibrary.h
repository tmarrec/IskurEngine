// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "renderer/scene/SceneUtils.h"

class SceneLibrary
{
  public:
    void Refresh();

    String ResolveSceneName(const String& sceneFile) const;

    const String& GetCurrentSceneFile() const;
    const Vector<SceneUtils::SceneListEntry>& GetAvailableScenes() const;
    const Vector<String>& GetLoadableScenes() const;
    const SceneUtils::SceneListEntry* FindScene(const String& sceneFile) const;
    bool CanLoadScene(const String& sceneFile) const;

    void SetCurrentSceneFile(const String& sceneFile);

  private:
    Vector<SceneUtils::SceneListEntry> m_AvailableScenes;
    Vector<String> m_LoadableScenes;
    String m_CurrentSceneFile;
};
