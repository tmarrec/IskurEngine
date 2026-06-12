// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "Types.h"

#include <cmath>

constexpr f32 IE_E = 2.71828182845904523536f;        // e
constexpr f32 IE_LOG2E = 1.44269504088896340736f;    // log2(e)
constexpr f32 IE_LOG10E = 0.434294481903251827651f;  // log10(e)
constexpr f32 IE_LN2 = 0.693147180559945309417f;     // ln(2)
constexpr f32 IE_LN10 = 2.30258509299404568402f;     // ln(10)
constexpr f32 IE_PI = 3.14159265358979323846f;       // pi
constexpr f32 IE_PI_2 = 1.57079632679489661923f;     // pi/2
constexpr f32 IE_PI_4 = 0.785398163397448309616f;    // pi/4
constexpr f32 IE_1_PI = 0.318309886183790671538f;    // 1/pi
constexpr f32 IE_2_PI = 0.636619772367581343076f;    // 2/pi
constexpr f32 IE_2_SQRTPI = 1.12837916709551257390f; // 2/sqrt(pi)
constexpr f32 IE_SQRT2 = 1.41421356237309504880f;    // sqrt(2)
constexpr f32 IE_SQRT1_2 = 0.707106781186547524401f; // 1/sqrt(2)

template <typename T> constexpr T IE_Clamp(T v, T lo, T hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

template <typename T> constexpr T IE_Max(T a, T b)
{
    return a < b ? b : a;
}

template <typename T> constexpr T IE_Min(T a, T b)
{
    return a < b ? a : b;
}

template <typename T> constexpr T IE_Fabs(T value)
{
    return std::fabs(value);
}

template <typename T> constexpr T IE_Sqrt(T value)
{
    return std::sqrt(value);
}

inline f32 IE_Sinf(f32 value)
{
    return std::sin(value);
}

inline f32 IE_Cosf(f32 value)
{
    return std::cos(value);
}

inline f32 IE_ComputeMaxBasisScale(const XMFLOAT4X4& transform)
{
    const f32 rowX = IE_Sqrt(transform._11 * transform._11 + transform._12 * transform._12 + transform._13 * transform._13);
    const f32 rowY = IE_Sqrt(transform._21 * transform._21 + transform._22 * transform._22 + transform._23 * transform._23);
    const f32 rowZ = IE_Sqrt(transform._31 * transform._31 + transform._32 * transform._32 + transform._33 * transform._33);
    return IE_Max(rowX, IE_Max(rowY, rowZ));
}

inline f32 IE_ComputeTransformSign(const XMFLOAT4X4& transform)
{
    const f32 det = transform._11 * (transform._22 * transform._33 - transform._23 * transform._32) - transform._12 * (transform._21 * transform._33 - transform._23 * transform._31) +
                    transform._13 * (transform._21 * transform._32 - transform._22 * transform._31);
    return det < 0.0f ? -1.0f : 1.0f;
}

template <typename T> constexpr bool IE_IsFinite(T value)
{
    return std::isfinite(value);
}

template <typename T> constexpr T IE_ToRadians(T degrees)
{
    return degrees * static_cast<T>(IE_PI) / static_cast<T>(180);
}

template <typename T> constexpr T IE_ToDegrees(T radians)
{
    return radians * static_cast<T>(180) / static_cast<T>(IE_PI);
}

constexpr u32 IE_DivRoundUp(u32 value, u32 divisor)
{
    return (value + divisor - 1) / divisor;
}

constexpr u32 IE_AlignUp(u32 value, u32 alignment)
{
    return (value + alignment - 1u) / alignment * alignment;
}
