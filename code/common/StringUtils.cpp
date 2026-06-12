// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "StringUtils.h"

#include <cctype>

String ToLowerAscii(String s)
{
    for (char& c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool EqualsIgnoreCaseAscii(const String& a, const String& b)
{
    return ToLowerAscii(a) == ToLowerAscii(b);
}
