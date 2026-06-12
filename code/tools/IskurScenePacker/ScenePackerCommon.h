// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Types.h"

#include <cmath>
#include <cstdlib>
#include <print>

[[noreturn]] inline void ScenePackerFatal(const char* message)
{
    std::println("Error: {}", message);
    std::exit(EXIT_FAILURE);
}

inline void ScenePackerRequire(const bool condition, const char* message)
{
    if (!condition)
    {
        ScenePackerFatal(message);
    }
}

inline bool IsFiniteF32(const f32 value)
{
    return std::isfinite(value);
}

inline bool IsFiniteFloat2(const XMFLOAT2& value)
{
    return IsFiniteF32(value.x) && IsFiniteF32(value.y);
}

inline bool IsFiniteFloat3(const XMFLOAT3& value)
{
    return IsFiniteF32(value.x) && IsFiniteF32(value.y) && IsFiniteF32(value.z);
}

inline bool IsFiniteFloat4(const XMFLOAT4& value)
{
    return IsFiniteF32(value.x) && IsFiniteF32(value.y) && IsFiniteF32(value.z) && IsFiniteF32(value.w);
}

inline bool IsFiniteFloat4x4(const XMFLOAT4X4& value)
{
    return IsFiniteF32(value._11) && IsFiniteF32(value._12) && IsFiniteF32(value._13) && IsFiniteF32(value._14) && IsFiniteF32(value._21) && IsFiniteF32(value._22) && IsFiniteF32(value._23) &&
           IsFiniteF32(value._24) && IsFiniteF32(value._31) && IsFiniteF32(value._32) && IsFiniteF32(value._33) && IsFiniteF32(value._34) && IsFiniteF32(value._41) && IsFiniteF32(value._42) &&
           IsFiniteF32(value._43) && IsFiniteF32(value._44);
}
