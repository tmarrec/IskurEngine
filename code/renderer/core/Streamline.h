// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <Windows.h>

#include "common/Types.h"

#include <sl.h>
#include <sl_pcl.h>
#include <sl_reflex.h>

struct ID3D12Device;

namespace Streamline
{
void CheckResult(sl::Result result);

void Init();
bool IsEnabled();
void VerifyPCLSupport(const LUID& adapterLuid);
void VerifyReflexSupport(const LUID& adapterLuid);
void VerifyDLSSSupport(const LUID& adapterLuid);
void VerifyDLSSGSupport(const LUID& adapterLuid);
bool IsDLSSGAvailable();
void InitPCLForCurrentThread(u32 threadId);
void VerifyReflexLowLatencyAvailable();
void ApplyReflexOptions();
u32 GetPCLStatsWindowMessage();
void SetPCLMarker(sl::PCLMarker marker, u32 frameIndex);
void SleepReflex(u32 frameIndex);
void SetD3DDevice(ID3D12Device* device);
void Shutdown();
} // namespace Streamline
