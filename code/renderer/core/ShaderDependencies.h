// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <dxcapi.h>

#include "common/Types.h"

struct ShaderSourceHashResult
{
    u64 hash = 0;
    bool valid = false;
};

HRESULT CreateTrackingDxcIncludeHandler(IDxcUtils* utils, Vector<String>& dependencies, ComPtr<IDxcIncludeHandler>& outHandler);
ShaderSourceHashResult ComputeShaderSourceHash(u8 shaderType, const String& filename, const Vector<String>& defines, const Vector<String>& dependencies);
