// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"
#include "renderer/core/Buffer.h"
#include "renderer/core/Texture.h"
#include "renderer/scene/Primitive.h"
#include "renderer/scene/RenderSceneTypes.h"
#include "shaders/CPUGPU.h"

class BindlessHeaps;
class RenderDevice;
struct LoadedScene;

class SceneResources
{
  public:
    SceneResources(RenderDevice& renderDevice, BindlessHeaps& bindlessHeaps);

    void Reset();
    void ImportScene(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    const SharedPtr<Buffer>& GetMaterialsBuffer() const;
    const Vector<Material>& GetMaterials() const;
    const Vector<Primitive>& GetPrimitives() const;
    Vector<Primitive>& GetPrimitives();
    const Vector<InstanceData>& GetInstances() const;
    Vector<InstanceData>& GetInstances();
    Vector<RTInstance> BuildRTInstances() const;

    u32 GetLinearSamplerIdx() const;

    bool AreInstancesDirty() const;
    void MarkInstancesDirty();
    void ClearInstancesDirty();

  private:
    void ImportSceneTextures(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    void ImportSceneSamplers(const LoadedScene& scene);
    void CreateDefaultSamplers();
    void ImportSceneMaterials(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    void ImportScenePrimitives(const LoadedScene& scene, const ComPtr<ID3D12GraphicsCommandList7>& cmd);
    void ImportSceneInstances(const LoadedScene& scene);

    RenderDevice& m_RenderDevice;
    BindlessHeaps& m_BindlessHeaps;

    SharedPtr<Buffer> m_MaterialsBuffer;
    SharedPtr<Buffer> m_VerticesBuffer;
    SharedPtr<Buffer> m_IndicesBuffer;
    SharedPtr<Buffer> m_MeshletsBuffer;
    SharedPtr<Buffer> m_MeshletVerticesBuffer;
    SharedPtr<Buffer> m_MeshletTrianglesBuffer;
    SharedPtr<Buffer> m_MeshletBoundsBuffer;
    Vector<Material> m_Materials;

    u32 m_LinearSamplerIdx = UINT_MAX;
    u32 m_DefaultWrapSamplerIdx = UINT_MAX;

    Vector<u32> m_TxhdToSrv;
    Vector<u32> m_SampToHeap;

    Vector<Primitive> m_Primitives;
    Vector<InstanceData> m_Instances;
    bool m_InstancesDirty = true;

    Vector<Texture> m_Textures;
};
