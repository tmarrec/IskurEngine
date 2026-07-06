// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <Windows.h>

#include <source_location>

struct ID3D12Device;

void IE_Assert(bool condition, const std::source_location& location = std::source_location::current());

void IE_SetDeviceRemovedReasonDevice(ID3D12Device* device);

bool IE_Try(HRESULT hr);

void IE_Check(HRESULT hr);
