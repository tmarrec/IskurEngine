// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/MathUtils.h"
#include "common/Types.h"
#include "renderer/core/RuntimeState.h"
#include "renderer/scene/SceneResources.h"

class DebugInstanceMotion
{
  public:
    void Reset()
    {
        m_WasActive = false;
        m_ElapsedTimeSeconds = 0.0f;
        m_BaseWorlds.clear();
    }

    void Update(SceneResources& sceneResources, const f32 deltaTimeSeconds)
    {
        Vector<InstanceData>& instances = sceneResources.GetInstances();

        if (!g_Settings.testMoveInstances)
        {
            if (!m_WasActive)
            {
                return;
            }

            if (m_BaseWorlds.size() == instances.size())
            {
                for (u32 i = 0; i < instances.size(); ++i)
                {
                    instances[i].world = m_BaseWorlds[i];
                }
                sceneResources.MarkInstancesDirty();
            }

            Reset();
            return;
        }

        if (!m_WasActive || m_BaseWorlds.size() != instances.size())
        {
            m_BaseWorlds.clear();
            m_BaseWorlds.reserve(instances.size());
            for (const InstanceData& instance : instances)
            {
                m_BaseWorlds.push_back(instance.world);
            }
            m_ElapsedTimeSeconds = 0.0f;
        }

        m_ElapsedTimeSeconds += IE_Max(deltaTimeSeconds, 0.0f);

        const u32 total = static_cast<u32>(instances.size());
        const u32 want = (g_Settings.testMoveInstancesCount == 0 || g_Settings.testMoveInstancesCount > total) ? total : g_Settings.testMoveInstancesCount;
        const f32 ratio = (total > 0) ? static_cast<f32>(want) / static_cast<f32>(total) : 0.0f;
        const f32 t = m_ElapsedTimeSeconds * g_Settings.testMoveInstancesSpeed * XM_2PI;
        const f32 amp = g_Settings.testMoveInstancesAmplitude;

        for (u32 i = 0; i < total; ++i)
        {
            const u32 hash = Hash32(i);
            if (Hash01(hash) > ratio)
            {
                continue;
            }

            const f32 phase0 = Hash01(hash ^ 0x9e3779b9u) * XM_2PI;
            const f32 phase1 = Hash01(hash ^ 0x7f4a7c15u) * XM_2PI;

            const f32 ox = amp * IE_Sinf(t + phase0);
            const f32 oz = amp * IE_Cosf(t + phase1);
            const f32 oy = amp * 0.2f * IE_Sinf(t + phase1);

            XMFLOAT4X4 world = m_BaseWorlds[i];
            world._41 += ox;
            world._42 += oy;
            world._43 += oz;
            instances[i].world = world;
        }

        sceneResources.MarkInstancesDirty();
        m_WasActive = true;
    }

  private:
    static u32 Hash32(u32 x)
    {
        x ^= x >> 16;
        x *= 0x7feb352d;
        x ^= x >> 15;
        x *= 0x846ca68b;
        x ^= x >> 16;
        return x;
    }

    static f32 Hash01(u32 x)
    {
        return static_cast<f32>((x >> 8) & 0x00FFFFFF) / static_cast<f32>(0x01000000);
    }

    bool m_WasActive = false;
    f32 m_ElapsedTimeSeconds = 0.0f;
    Vector<XMFLOAT4X4> m_BaseWorlds;
};
