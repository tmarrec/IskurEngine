// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "renderer/scene/SceneLibrary.h"

void SceneLibrary::Refresh()
{
    m_AvailableScenes = SceneUtils::EnumerateAvailableScenes();
    m_LoadableScenes.clear();
    m_LoadableScenes.reserve(m_AvailableScenes.size());
    for (const SceneUtils::SceneListEntry& scene : m_AvailableScenes)
    {
        if (!scene.outOfDate)
        {
            m_LoadableScenes.push_back(scene.name);
        }
    }

    m_CurrentSceneFile = SceneUtils::ResolveSceneNameFromList(m_CurrentSceneFile, m_AvailableScenes);
}

String SceneLibrary::ResolveSceneName(const String& sceneFile) const
{
    return SceneUtils::ResolveSceneNameFromList(sceneFile, m_AvailableScenes);
}

const String& SceneLibrary::GetCurrentSceneFile() const
{
    return m_CurrentSceneFile;
}

const Vector<SceneUtils::SceneListEntry>& SceneLibrary::GetAvailableScenes() const
{
    return m_AvailableScenes;
}

const Vector<String>& SceneLibrary::GetLoadableScenes() const
{
    return m_LoadableScenes;
}

const SceneUtils::SceneListEntry* SceneLibrary::FindScene(const String& sceneFile) const
{
    return SceneUtils::FindSceneInList(sceneFile, m_AvailableScenes);
}

bool SceneLibrary::CanLoadScene(const String& sceneFile) const
{
    const SceneUtils::SceneListEntry* scene = FindScene(sceneFile);
    return scene != nullptr && !scene->outOfDate;
}

void SceneLibrary::SetCurrentSceneFile(const String& sceneFile)
{
    m_CurrentSceneFile = sceneFile;
}
