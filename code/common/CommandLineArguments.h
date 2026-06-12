// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include "Types.h"

struct CommandLineArguments
{
    String sceneFile;
    bool gpuValidation = false;
};

void ProcessCommandLineArguments(i32 argc, char** argv);

const CommandLineArguments& GetCommandLineArguments();

String GetWindowTitle();
