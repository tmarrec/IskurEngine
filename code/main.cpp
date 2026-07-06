// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "common/CommandLineArguments.h"
#include "common/Log.h"
#include "renderer/Renderer.h"
#include "renderer/core/Streamline.h"
#include "window/Window.h"

extern "C"
{
    __declspec(dllexport) extern const UINT D3D12SDKVersion = 619;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

i32 WINAPI WinMain(const HINSTANCE hInstance, HINSTANCE, LPSTR, const i32 nShowCmd)
{
    IE_Check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

    IE_ResetLogFile();
    IE_LogInfo("Log file: {}", IE_GetLogFilePath().string());

    ProcessCommandLineArguments(__argc, __argv);
    Streamline::Init();

    Window::RunInfo runInfo;
    runInfo.resolution = {2560, 1440}; // 3840, 2160
    runInfo.name = "Iskur Engine";
    runInfo.title = GetWindowTitle();
    runInfo.hInstance = hInstance;
    runInfo.nShowCmd = nShowCmd;

    Window window;
    Renderer renderer(window);
    window.Run(renderer, runInfo);

    Streamline::Shutdown();

    CoUninitialize();

    return 0;
}
