// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "tools/IskurScenePacker/MeshPacker.h"

#include "tools/IskurScenePacker/ScenePackerCommon.h"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <meshoptimizer.h>
#include <mikktspace.h>
#include <print>

using namespace DirectX;
using namespace IEPack;
namespace fs = std::filesystem;

namespace
{
static XMMATRIX RowMatFromColArray(const f32 Mc[16])
{
    return XMMatrixSet(Mc[0], Mc[1], Mc[2], Mc[3], Mc[4], Mc[5], Mc[6], Mc[7], Mc[8], Mc[9], Mc[10], Mc[11], Mc[12], Mc[13], Mc[14], Mc[15]);
}

static XMMATRIX NodeLocalMatrix_Row(const fastgltf::Node& n)
{
    const fastgltf::math::fmat4x4 m = fastgltf::getTransformMatrix(n, fastgltf::math::fmat4x4(1.0f));
    f32 Mc[16] = {
        m.col(0).x(), m.col(0).y(), m.col(0).z(), m.col(0).w(), m.col(1).x(), m.col(1).y(), m.col(1).z(), m.col(1).w(),
        m.col(2).x(), m.col(2).y(), m.col(2).z(), m.col(2).w(), m.col(3).x(), m.col(3).y(), m.col(3).z(), m.col(3).w(),
    };
    return RowMatFromColArray(Mc);
}

static f32 SignNotZeroF(f32 v)
{
    return (v >= 0.0f) ? 1.0f : -1.0f;
}

static XMFLOAT3 NormalizeSafe(const XMFLOAT3& n)
{
    const f32 len2 = n.x * n.x + n.y * n.y + n.z * n.z;
    if (len2 <= 1e-20f)
    {
        return XMFLOAT3(0.0f, 0.0f, 1.0f);
    }
    const f32 invLen = 1.0f / std::sqrt(len2);
    return XMFLOAT3(n.x * invLen, n.y * invLen, n.z * invLen);
}

static u32 PackNormalOctSnorm16(const XMFLOAT3& inNormal)
{
    XMFLOAT3 n = NormalizeSafe(inNormal);
    const f32 invL1 = 1.0f / (std::abs(n.x) + std::abs(n.y) + std::abs(n.z));
    f32 ex = n.x * invL1;
    f32 ey = n.y * invL1;
    if (n.z < 0.0f)
    {
        const f32 ox = (1.0f - std::abs(ey)) * SignNotZeroF(ex);
        const f32 oy = (1.0f - std::abs(ex)) * SignNotZeroF(ey);
        ex = ox;
        ey = oy;
    }

    const auto toSnorm16 = [](f32 v) -> i16 {
        v = std::clamp(v, -1.0f, 1.0f);
        i32 q = static_cast<i32>(std::lround(v * 32767.0f));
        q = std::clamp(q, -32767, 32767);
        return static_cast<i16>(q);
    };

    const u16 qx = static_cast<u16>(toSnorm16(ex));
    const u16 qy = static_cast<u16>(toSnorm16(ey));
    return static_cast<u32>(qx) | (static_cast<u32>(qy) << 16);
}

static XMFLOAT3 UnpackNormalOctSnorm16(u32 packed)
{
    const i16 qx = static_cast<i16>(packed & 0xFFFFu);
    const i16 qy = static_cast<i16>((packed >> 16) & 0xFFFFu);

    f32 ex = static_cast<f32>(qx) / 32767.0f;
    f32 ey = static_cast<f32>(qy) / 32767.0f;
    ex = std::max(-1.0f, ex);
    ey = std::max(-1.0f, ey);

    f32 x = ex;
    f32 y = ey;
    f32 z = 1.0f - std::abs(x) - std::abs(y);
    if (z < 0.0f)
    {
        const f32 ox = (1.0f - std::abs(y)) * SignNotZeroF(x);
        const f32 oy = (1.0f - std::abs(x)) * SignNotZeroF(y);
        x = ox;
        y = oy;
    }
    return NormalizeSafe(XMFLOAT3(x, y, z));
}

static u32 PackTexCoordHalf2(const XMFLOAT2& uv)
{
    const u16 ux = DirectX::PackedVector::XMConvertFloatToHalf(uv.x);
    const u16 uy = DirectX::PackedVector::XMConvertFloatToHalf(uv.y);
    return static_cast<u32>(ux) | (static_cast<u32>(uy) << 16);
}

static XMFLOAT2 UnpackTexCoordHalf2(u32 packed)
{
    const u16 ux = static_cast<u16>(packed & 0xFFFFu);
    const u16 uy = static_cast<u16>((packed >> 16) & 0xFFFFu);
    return XMFLOAT2(DirectX::PackedVector::XMConvertHalfToFloat(ux), DirectX::PackedVector::XMConvertHalfToFloat(uy));
}

struct PackedColorRGBA16Unorm
{
    u32 lo;
    u32 hi;
};

static PackedColorRGBA16Unorm PackColorRGBA16Unorm(const XMFLOAT4& color)
{
    const auto toUnorm16 = [](f32 v) -> u32 {
        const f32 c = std::clamp(v, 0.0f, 1.0f);
        const i32 q = static_cast<i32>(std::lround(c * 65535.0f));
        return static_cast<u32>(std::clamp(q, 0, 65535));
    };

    const u32 r = toUnorm16(color.x);
    const u32 g = toUnorm16(color.y);
    const u32 b = toUnorm16(color.z);
    const u32 a = toUnorm16(color.w);
    return PackedColorRGBA16Unorm{r | (g << 16), b | (a << 16)};
}

static u32 PackTangentR10G10B10A2(const XMFLOAT3& inTangent, f32 handedness)
{
    XMFLOAT3 t = inTangent;
    const f32 len2 = t.x * t.x + t.y * t.y + t.z * t.z;
    if (len2 <= 1e-20f)
    {
        t = XMFLOAT3(1.0f, 0.0f, 0.0f);
    }
    else
    {
        const f32 invLen = 1.0f / std::sqrt(len2);
        t.x *= invLen;
        t.y *= invLen;
        t.z *= invLen;
    }

    const auto toUnorm10 = [](f32 v) -> u32 {
        const f32 u = std::clamp(v * 0.5f + 0.5f, 0.0f, 1.0f);
        const i32 q = static_cast<i32>(std::lround(u * 1023.0f));
        return static_cast<u32>(std::clamp(q, 0, 1023));
    };

    const u32 x = toUnorm10(t.x);
    const u32 y = toUnorm10(t.y);
    const u32 z = toUnorm10(t.z);
    const u32 a2 = (handedness < 0.0f) ? 0u : 3u;
    return x | (y << 10) | (z << 20) | (a2 << 30);
}

// ---- MikkTSpace ----
static int mk_getNumFaces(const SMikkTSpaceContext* ctx);
static int mk_getNumVerticesOfFace(const SMikkTSpaceContext*, const int)
{
    return 3;
}
static void mk_getPosition(const SMikkTSpaceContext* ctx, f32 out[3], const int f, const int v);
static void mk_getNormal(const SMikkTSpaceContext* ctx, f32 out[3], const int f, const int v);
static void mk_getTexCoord(const SMikkTSpaceContext* ctx, f32 out[2], const int f, const int v);
static void mk_setTSpaceBasic(const SMikkTSpaceContext* ctx, const f32 t[3], const f32 sign, const int f, const int v);

struct MikkUserData
{
    const Vector<u32>* indices;
    Vector<Vertex>* verts;
};

static void ComputeTangentsMikk(const Vector<u32>& idx, Vector<Vertex>& verts)
{
    SMikkTSpaceInterface i{};
    i.m_getNumFaces = mk_getNumFaces;
    i.m_getNumVerticesOfFace = mk_getNumVerticesOfFace;
    i.m_getPosition = mk_getPosition;
    i.m_getNormal = mk_getNormal;
    i.m_getTexCoord = mk_getTexCoord;
    i.m_setTSpaceBasic = mk_setTSpaceBasic;

    MikkUserData ud{&idx, &verts};
    SMikkTSpaceContext c{};
    c.m_pInterface = &i;
    c.m_pUserData = &ud;
    genTangSpaceDefault(&c);
}

static int mk_getNumFaces(const SMikkTSpaceContext* ctx)
{
    auto* ud = static_cast<const MikkUserData*>(ctx->m_pUserData);
    return static_cast<int>(ud->indices->size() / 3);
}

static void mk_getPosition(const SMikkTSpaceContext* ctx, f32 out[3], const int f, const int v)
{
    auto* ud = static_cast<const MikkUserData*>(ctx->m_pUserData);
    u32 i = (*ud->indices)[static_cast<size_t>(f) * 3 + static_cast<size_t>(v)];
    auto& P = (*ud->verts)[i].position;
    out[0] = P.x;
    out[1] = P.y;
    out[2] = P.z;
}

static void mk_getNormal(const SMikkTSpaceContext* ctx, f32 out[3], const int f, const int v)
{
    auto* ud = static_cast<const MikkUserData*>(ctx->m_pUserData);
    u32 i = (*ud->indices)[static_cast<size_t>(f) * 3 + static_cast<size_t>(v)];
    XMFLOAT3 N = UnpackNormalOctSnorm16((*ud->verts)[i].normalPacked);
    out[0] = N.x;
    out[1] = N.y;
    out[2] = N.z;
}

static void mk_getTexCoord(const SMikkTSpaceContext* ctx, f32 out[2], const int f, const int v)
{
    auto* ud = static_cast<const MikkUserData*>(ctx->m_pUserData);
    u32 i = (*ud->indices)[static_cast<size_t>(f) * 3 + static_cast<size_t>(v)];
    XMFLOAT2 uv = UnpackTexCoordHalf2((*ud->verts)[i].texCoordPacked);
    out[0] = uv.x;
    out[1] = uv.y;
}

static void mk_setTSpaceBasic(const SMikkTSpaceContext* ctx, const f32 t[3], const f32 s, const int f, const int v)
{
    auto* ud = static_cast<MikkUserData*>(ctx->m_pUserData);
    u32 i = (*ud->indices)[static_cast<size_t>(f) * 3 + static_cast<size_t>(v)];
    const f32 handedness = -s;
    (*ud->verts)[i].tangentPacked = PackTangentR10G10B10A2(XMFLOAT3(t[0], t[1], t[2]), handedness);
}

static PrimRecord BuildOnePrimitive(const fastgltf::Asset& asset, size_t meshIdx, size_t primIdx, Vector<Vertex>& blobVertices, Vector<u32>& blobIndices, Vector<IskurMeshlet>& blobMeshlets,
                                    Vector<u32>& blobMLVerts, Vector<u8>& blobMLTris, Vector<MeshletBounds>& blobMLBounds, const OpacityMicromapPacker& opacityMicromapPacker,
                                    OpacityMicromapPackData& opacityMicromaps)
{
    const auto& gltfPrim = asset.meshes[meshIdx].primitives[primIdx];
    if (gltfPrim.type != fastgltf::PrimitiveType::Triangles)
    {
        ScenePackerFatal("Only triangle primitives are supported");
    }

    const u32 materialIndex = gltfPrim.materialIndex ? static_cast<u32>(*gltfPrim.materialIndex) : 0u;

    auto posAttr = gltfPrim.findAttribute("POSITION");
    ScenePackerRequire(posAttr != gltfPrim.attributes.end(), "Primitive missing POSITION attribute");
    const auto& posAcc = asset.accessors[posAttr->accessorIndex];
    const size_t positionCount = static_cast<size_t>(posAcc.count);
    ScenePackerRequire(positionCount > 0, "Primitive has zero POSITION vertices");

    Vector<XMFLOAT3> normals;
    Vector<XMFLOAT2> texcoords;
    Vector<XMFLOAT4> colors;

    if (auto it = gltfPrim.findAttribute("NORMAL"); it != gltfPrim.attributes.end())
    {
        const auto& acc = asset.accessors[it->accessorIndex];
        ScenePackerRequire(static_cast<size_t>(acc.count) == positionCount, "NORMAL count must match POSITION count");
        normals.resize(positionCount);
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, acc, [&](fastgltf::math::fvec3 n, std::size_t i) { normals[i] = XMFLOAT3(n.x(), n.y(), n.z()); });
        for (const XMFLOAT3& n : normals)
        {
            ScenePackerRequire(IsFiniteFloat3(n), "NORMAL contains NaN/Inf");
        }
    }
    if (auto it = gltfPrim.findAttribute("TEXCOORD_0"); it != gltfPrim.attributes.end())
    {
        const auto& acc = asset.accessors[it->accessorIndex];
        ScenePackerRequire(static_cast<size_t>(acc.count) == positionCount, "TEXCOORD_0 count must match POSITION count");
        texcoords.resize(positionCount);
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(asset, acc, [&](fastgltf::math::fvec2 uv, std::size_t i) { texcoords[i] = XMFLOAT2(uv.x(), uv.y()); });
        for (const XMFLOAT2& uv : texcoords)
        {
            ScenePackerRequire(IsFiniteFloat2(uv), "TEXCOORD_0 contains NaN/Inf");
        }
    }
    if (auto it = gltfPrim.findAttribute("COLOR_0"); it != gltfPrim.attributes.end())
    {
        const auto& acc = asset.accessors[it->accessorIndex];
        ScenePackerRequire(static_cast<size_t>(acc.count) == positionCount, "COLOR_0 count must match POSITION count");
        colors.assign(positionCount, XMFLOAT4(1, 1, 1, 1));
        if (acc.type == fastgltf::AccessorType::Vec3)
        {
            fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, acc, [&](fastgltf::math::fvec3 c, std::size_t i) { colors[i] = XMFLOAT4(c.x(), c.y(), c.z(), 1.0f); });
        }
        else if (acc.type == fastgltf::AccessorType::Vec4)
        {
            fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(asset, acc, [&](fastgltf::math::fvec4 c, std::size_t i) { colors[i] = XMFLOAT4(c.x(), c.y(), c.z(), c.w()); });
        }
        else
        {
            ScenePackerFatal("COLOR_0 must be vec3 or vec4");
        }
        for (const XMFLOAT4& color : colors)
        {
            ScenePackerRequire(IsFiniteFloat4(color), "COLOR_0 contains NaN/Inf");
        }
    }

    Vector<Vertex> initialVertices;
    {
        initialVertices.resize(positionCount);
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, posAcc, [&](fastgltf::math::fvec3 pos, std::size_t i) {
            Vertex v;
            v.position = XMFLOAT3(pos.x(), pos.y(), pos.z());
            ScenePackerRequire(IsFiniteFloat3(v.position), "POSITION contains NaN/Inf");
            if (!normals.empty())
            {
                const XMFLOAT3 n = normals[i];
                f32 len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                const XMFLOAT3 nNorm = (len > 0) ? XMFLOAT3(n.x / len, n.y / len, n.z / len) : XMFLOAT3(0, 0, 1);
                v.normalPacked = PackNormalOctSnorm16(nNorm);
            }
            else
            {
                v.normalPacked = PackNormalOctSnorm16(XMFLOAT3(0, 0, 1));
            }
            const XMFLOAT2 uv = (!texcoords.empty()) ? texcoords[i] : XMFLOAT2(0, 0);
            ScenePackerRequire(IsFiniteFloat2(uv), "TEXCOORD_0 contains NaN/Inf");
            v.texCoordPacked = PackTexCoordHalf2(uv);
            const XMFLOAT4 color = (!colors.empty()) ? colors[i] : XMFLOAT4(1, 1, 1, 1);
            ScenePackerRequire(IsFiniteFloat4(color), "COLOR_0 contains NaN/Inf");
            const PackedColorRGBA16Unorm packedColor = PackColorRGBA16Unorm(color);
            v.colorPackedLo = packedColor.lo;
            v.colorPackedHi = packedColor.hi;
            v.tangentPacked = PackTangentR10G10B10A2(XMFLOAT3(1, 0, 0), 1.0f);
            initialVertices[i] = v;
        });
    }

    Vector<u32> initialIndices;
    if (gltfPrim.indicesAccessor)
    {
        const auto& acc = asset.accessors[*gltfPrim.indicesAccessor];
        initialIndices.resize(acc.count);
        if (acc.componentType == fastgltf::ComponentType::UnsignedByte)
        {
            Vector<u8> tmp(acc.count);
            fastgltf::copyFromAccessor<u8>(asset, acc, tmp.data());
            for (size_t i = 0; i < tmp.size(); ++i)
            {
                initialIndices[i] = tmp[i];
            }
        }
        else if (acc.componentType == fastgltf::ComponentType::UnsignedShort)
        {
            Vector<u16> tmp(acc.count);
            fastgltf::copyFromAccessor<u16>(asset, acc, tmp.data());
            for (size_t i = 0; i < tmp.size(); ++i)
            {
                initialIndices[i] = tmp[i];
            }
        }
        else if (acc.componentType == fastgltf::ComponentType::UnsignedInt)
        {
            fastgltf::copyFromAccessor<u32>(asset, acc, initialIndices.data());
        }
        else
        {
            ScenePackerFatal("Unsupported index component type");
        }
    }
    else
    {
        initialIndices.resize(initialVertices.size());
        for (u32 i = 0; i < static_cast<u32>(initialVertices.size()); ++i)
        {
            initialIndices[i] = i;
        }
    }

    ScenePackerRequire((initialIndices.size() % 3) == 0, "Primitive index count must be divisible by 3");
    const size_t vertexCount = initialVertices.size();
    for (u32 idx : initialIndices)
    {
        ScenePackerRequire(static_cast<size_t>(idx) < vertexCount, "Primitive index out of range for POSITION accessor");
    }

    if (normals.empty())
    {
        for (size_t i = 0; i < initialIndices.size(); i += 3)
        {
            u32 i0 = initialIndices[i + 0], i1 = initialIndices[i + 1], i2 = initialIndices[i + 2];
            const XMFLOAT3 &v0 = initialVertices[i0].position, &v1 = initialVertices[i1].position, &v2 = initialVertices[i2].position;
            f32 e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
            f32 e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
            f32 nx = e1y * e2z - e1z * e2y;
            f32 ny = e1z * e2x - e1x * e2z;
            f32 nz = e1x * e2y - e1y * e2x;
            f32 len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len > 0)
            {
                nx /= len;
                ny /= len;
                nz /= len;
            }
            XMFLOAT3 n(nx, ny, nz);
            const u32 packedN = PackNormalOctSnorm16(n);
            initialVertices[i0].normalPacked = packedN;
            initialVertices[i1].normalPacked = packedN;
            initialVertices[i2].normalPacked = packedN;
        }
    }
    if (!texcoords.empty())
    {
        ComputeTangentsMikk(initialIndices, initialVertices);
    }

    Vector<u32> remap(initialIndices.size());
    const size_t totalVertices = meshopt_generateVertexRemap(remap.data(), initialIndices.data(), initialIndices.size(), initialVertices.data(), initialVertices.size(), sizeof(Vertex));
    Vector<u32> outIndices(initialIndices.size());
    meshopt_remapIndexBuffer(outIndices.data(), initialIndices.data(), initialIndices.size(), remap.data());
    Vector<Vertex> outVertices(totalVertices);
    meshopt_remapVertexBuffer(outVertices.data(), initialVertices.data(), initialVertices.size(), sizeof(Vertex), remap.data());
    meshopt_optimizeVertexCache(outIndices.data(), outIndices.data(), outIndices.size(), outVertices.size());
    meshopt_optimizeOverdraw(outIndices.data(), outIndices.data(), outIndices.size(), &outVertices[0].position.x, outVertices.size(), sizeof(Vertex), 1.05f);
    meshopt_optimizeVertexFetch(outVertices.data(), outIndices.data(), outIndices.size(), outVertices.data(), outVertices.size(), sizeof(Vertex));

    constexpr size_t maxVertices = 64, maxTriangles = 126;
    constexpr f32 coneWeight = 0.25f;
    const size_t maxMeshlets = meshopt_buildMeshletsBound(outIndices.size(), maxVertices, maxTriangles);
    Vector<meshopt_Meshlet> temp(maxMeshlets);
    Vector<u32> mlVerts(maxMeshlets * maxVertices);
    Vector<u8> mlTris(maxMeshlets * maxTriangles * 3);
    const size_t meshletCount = meshopt_buildMeshlets(temp.data(), mlVerts.data(), mlTris.data(), outIndices.data(), outIndices.size(), &outVertices[0].position.x, outVertices.size(), sizeof(Vertex),
                                                      maxVertices, maxTriangles, coneWeight);
    temp.resize(meshletCount);
    if (!temp.empty())
    {
        const auto& last = temp.back();
        mlVerts.resize(last.vertex_offset + last.vertex_count);
        mlTris.resize(last.triangle_offset + ((last.triangle_count * 3 + 3) & ~3));
    }

    Vector<MeshletBounds> mlBounds;
    mlBounds.reserve(temp.size());
    for (const auto& m : temp)
    {
        meshopt_optimizeMeshlet(&mlVerts[m.vertex_offset], &mlTris[m.triangle_offset], m.triangle_count, m.vertex_count);
        meshopt_Bounds b = meshopt_computeMeshletBounds(&mlVerts[m.vertex_offset], &mlTris[m.triangle_offset], m.triangle_count, &outVertices[0].position.x, outVertices.size(), sizeof(Vertex));
        MeshletBounds mb;
        mb.center = XMFLOAT3(b.center[0], b.center[1], b.center[2]);
        mb.radius = b.radius;
        mb.cone_apex = XMFLOAT3(b.cone_apex[0], b.cone_apex[1], b.cone_apex[2]);
        mb.cone_axis = XMFLOAT3(b.cone_axis[0], b.cone_axis[1], b.cone_axis[2]);
        mb.cone_cutoff = b.cone_cutoff;
        ScenePackerRequire(IsFiniteFloat3(mb.center), "Meshlet bounds center contains NaN/Inf");
        ScenePackerRequire(IsFiniteF32(mb.radius) && mb.radius >= 0.0f, "Meshlet bounds radius is invalid");
        ScenePackerRequire(IsFiniteFloat3(mb.cone_apex) && IsFiniteFloat3(mb.cone_axis) && IsFiniteF32(mb.cone_cutoff), "Meshlet cone data contains NaN/Inf");
        mb.coneAxisAndCutoff = (static_cast<u32>(static_cast<u8>(b.cone_axis_s8[0]))) | (static_cast<u32>(static_cast<u8>(b.cone_axis_s8[1])) << 8) |
                               (static_cast<u32>(static_cast<u8>(b.cone_axis_s8[2])) << 16) | (static_cast<u32>(static_cast<u8>(b.cone_cutoff_s8)) << 24);
        mlBounds.push_back(mb);
    }

    Vector<IskurMeshlet> meshlets(temp.size());
    for (size_t i = 0; i < temp.size(); ++i)
    {
        meshlets[i].vertexOffset = temp[i].vertex_offset;
        meshlets[i].triangleOffset = temp[i].triangle_offset;
        meshlets[i].vertexCount = temp[i].vertex_count;
        meshlets[i].triangleCount = temp[i].triangle_count;
    }

    XMFLOAT3 localBoundsCenter = XMFLOAT3(0.0f, 0.0f, 0.0f);
    f32 localBoundsRadius = 0.0f;
    if (!outVertices.empty())
    {
        XMFLOAT3 minPos = outVertices[0].position;
        XMFLOAT3 maxPos = outVertices[0].position;
        for (const Vertex& v : outVertices)
        {
            minPos.x = std::min(minPos.x, v.position.x);
            minPos.y = std::min(minPos.y, v.position.y);
            minPos.z = std::min(minPos.z, v.position.z);
            maxPos.x = std::max(maxPos.x, v.position.x);
            maxPos.y = std::max(maxPos.y, v.position.y);
            maxPos.z = std::max(maxPos.z, v.position.z);
        }

        localBoundsCenter.x = 0.5f * (minPos.x + maxPos.x);
        localBoundsCenter.y = 0.5f * (minPos.y + maxPos.y);
        localBoundsCenter.z = 0.5f * (minPos.z + maxPos.z);

        f32 maxDistSq = 0.0f;
        for (const Vertex& v : outVertices)
        {
            const f32 dx = v.position.x - localBoundsCenter.x;
            const f32 dy = v.position.y - localBoundsCenter.y;
            const f32 dz = v.position.z - localBoundsCenter.z;
            const f32 distSq = dx * dx + dy * dy + dz * dz;
            maxDistSq = std::max(maxDistSq, distSq);
        }
        localBoundsRadius = std::sqrt(maxDistSq);
    }
    ScenePackerRequire(IsFiniteFloat3(localBoundsCenter), "Primitive local bounds center contains NaN/Inf");
    ScenePackerRequire(IsFiniteF32(localBoundsRadius) && localBoundsRadius >= 0.0f, "Primitive local bounds radius is invalid");

    PrimRecord r;
    r.meshIndex = static_cast<u32>(meshIdx);
    r.primIndex = static_cast<u32>(primIdx);
    r.materialIndex = materialIndex;
    ScenePackerRequire(outVertices.size() <= UINT32_MAX, "Primitive vertex count exceeds pack format limits");
    ScenePackerRequire(outIndices.size() <= UINT32_MAX, "Primitive index count exceeds pack format limits");
    ScenePackerRequire(meshlets.size() <= UINT32_MAX, "Primitive meshlet count exceeds pack format limits");
    r.vertexCount = static_cast<u32>(outVertices.size());
    r.indexCount = static_cast<u32>(outIndices.size());
    r.meshletCount = static_cast<u32>(meshlets.size());
    ScenePackerRequire(mlVerts.size() <= UINT32_MAX, "Primitive meshlet vertex data exceeds pack format limits");
    ScenePackerRequire(mlTris.size() <= UINT32_MAX, "Primitive meshlet triangle data exceeds pack format limits");
    r.mlVertsCount = static_cast<u32>(mlVerts.size());
    r.mlTrisByteCount = static_cast<u32>(mlTris.size());
    r.vertexByteOffset = blobVertices.size() * sizeof(Vertex);
    r.indexByteOffset = blobIndices.size() * sizeof(u32);
    r.meshletsByteOffset = blobMeshlets.size() * sizeof(IskurMeshlet);
    r.mlVertsByteOffset = blobMLVerts.size() * sizeof(u32);
    r.mlTrisByteOffset = blobMLTris.size();
    r.mlBoundsByteOffset = blobMLBounds.size() * sizeof(MeshletBounds);
    r.ommIndexOffset = 0;
    r.ommIndexCount = 0;
    r.ommDescOffset = 0;
    r.ommDescCount = 0;
    r.ommDataByteOffset = 0;
    r.ommDataByteSize = 0;
    r.ommFormat = 0;
    r.localBoundsCenter = localBoundsCenter;
    r.localBoundsRadius = localBoundsRadius;
    opacityMicromapPacker.BuildPrimitive(materialIndex, meshIdx, primIdx, !texcoords.empty(), outVertices, outIndices, r, opacityMicromaps);

    blobVertices.insert(blobVertices.end(), outVertices.begin(), outVertices.end());
    blobIndices.insert(blobIndices.end(), outIndices.begin(), outIndices.end());
    blobMeshlets.insert(blobMeshlets.end(), meshlets.begin(), meshlets.end());
    blobMLVerts.insert(blobMLVerts.end(), mlVerts.begin(), mlVerts.end());
    blobMLTris.insert(blobMLTris.end(), mlTris.begin(), mlTris.end());
    blobMLBounds.insert(blobMLBounds.end(), mlBounds.begin(), mlBounds.end());

    std::println("[prim] mesh={} prim={}  v={} i={} m={} ommEntries={}", r.meshIndex, r.primIndex, r.vertexCount, r.indexCount, r.meshletCount, r.ommDescCount);

    return r;
}

static void BuildMeshPrimToPrimIndex(const Vector<PrimRecord>& prims, Vector<Vector<u32>>& map, size_t meshCount)
{
    map.resize(meshCount);
    for (u32 pi = 0; pi < prims.size(); ++pi)
    {
        const auto& pr = prims[pi];
        auto& vec = map[pr.meshIndex];
        if (vec.size() <= pr.primIndex)
        {
            vec.resize(pr.primIndex + 1, UINT32_MAX);
        }
        vec[pr.primIndex] = pi;
    }
}

static void GatherInstances_Recursive(const fastgltf::Asset& asset, size_t nodeIndex, const Vector<Vector<u32>>& meshPrimToPrimIndex, const XMMATRIX& parentWorld, Vector<InstanceRecord>& out)
{
    const fastgltf::Node& n = asset.nodes[nodeIndex];
    XMMATRIX world = XMMatrixMultiply(NodeLocalMatrix_Row(n), parentWorld);
    if (n.meshIndex && *n.meshIndex < asset.meshes.size())
    {
        const auto& m = asset.meshes[*n.meshIndex];
        for (size_t p = 0; p < m.primitives.size(); ++p)
        {
            u32 primIndex = UINT32_MAX;
            if (*n.meshIndex < meshPrimToPrimIndex.size())
            {
                const auto& vec = meshPrimToPrimIndex[*n.meshIndex];
                if (p < vec.size())
                {
                    primIndex = vec[p];
                }
            }
            if (primIndex == UINT32_MAX)
            {
                continue;
            }
            InstanceRecord inst{};
            inst.primIndex = primIndex;
            XMStoreFloat4x4(&inst.world, world);
            ScenePackerRequire(IsFiniteFloat4x4(inst.world), "Instance world matrix contains NaN/Inf");
            XMVECTOR det;
            const XMMATRIX worldInv = XMMatrixInverse(&det, world);
            XMFLOAT4X4 worldInv4x4;
            XMStoreFloat4x4(&worldInv4x4, worldInv);
            ScenePackerRequire(IsFiniteF32(XMVectorGetX(det)) && IsFiniteFloat4x4(worldInv4x4), "Instance world matrix is non-invertible");
            out.push_back(inst);
        }
    }
    for (size_t child : n.children)
    {
        if (child < asset.nodes.size())
        {
            GatherInstances_Recursive(asset, child, meshPrimToPrimIndex, world, out);
        }
    }
}

static void BuildInstanceTable(const fastgltf::Asset& asset, const Vector<PrimRecord>& prims, Vector<InstanceRecord>& out)
{
    ScenePackerRequire(!asset.scenes.empty(), "glTF must contain at least one scene");
    Vector<Vector<u32>> map;
    BuildMeshPrimToPrimIndex(prims, map, asset.meshes.size());
    size_t sceneIndex = asset.defaultScene.value_or(0);
    if (sceneIndex >= asset.scenes.size())
    {
        sceneIndex = 0;
    }
    const XMMATRIX I = XMMatrixIdentity();
    for (size_t nodeIdx : asset.scenes[sceneIndex].nodeIndices)
    {
        if (nodeIdx < asset.nodes.size())
        {
            GatherInstances_Recursive(asset, nodeIdx, map, I, out);
        }
    }
}

} // namespace

MeshPackData BuildMeshPackData(const fs::path& glbPath, const fastgltf::Asset& asset)
{
    MeshPackData data;
    OpacityMicromapPacker opacityMicromapPacker(glbPath, asset);

    for (size_t meshIndex = 0; meshIndex < asset.meshes.size(); ++meshIndex)
    {
        const fastgltf::Mesh& mesh = asset.meshes[meshIndex];
        for (size_t primitiveIndex = 0; primitiveIndex < mesh.primitives.size(); ++primitiveIndex)
        {
            data.primitives.push_back(BuildOnePrimitive(asset, meshIndex, primitiveIndex, data.vertices, data.indices, data.meshlets, data.meshletVertices, data.meshletTriangles, data.meshletBounds,
                                                        opacityMicromapPacker, data.opacityMicromaps));
        }
    }

    BuildInstanceTable(asset, data.primitives, data.instances);
    return data;
}
