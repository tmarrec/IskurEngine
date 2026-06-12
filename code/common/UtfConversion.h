// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

#include "Types.h"

std::wstring Utf8ToWide(const String& text);
String WideToUtf8(const wchar_t* text);
