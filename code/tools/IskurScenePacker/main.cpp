// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#include "common/IskurPackFormat.h"
#include "common/ScenePathUtils.h"
#include "common/StringUtils.h"
#include "tools/IskurScenePacker/ScenePackWriter.h"
#include "tools/IskurScenePacker/ScenePackerCommon.h"

#include <Objbase.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <print>

namespace fs = std::filesystem;
using namespace IEPack;

namespace
{
bool IsGlbFile(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return false;
    }

    char magic[4];
    file.read(magic, sizeof(magic));
    return file && magic[0] == 'g' && magic[1] == 'l' && magic[2] == 'T' && magic[3] == 'F';
}

bool ResolveSceneSourcePath(const fs::path& sourceRoot, const String& sceneArg, fs::path& outGlbPath)
{
    const String stem = ScenePathUtils::SceneStemFromArg(sceneArg);
    const fs::path direct = sourceRoot / (stem + ".glb");
    if (fs::exists(direct) && fs::is_regular_file(direct) && IsGlbFile(direct))
    {
        outGlbPath = direct;
        return true;
    }

    if (!fs::exists(sourceRoot) || !fs::is_directory(sourceRoot))
    {
        return false;
    }

    for (const fs::directory_entry& entry : fs::directory_iterator(sourceRoot))
    {
        if (!entry.is_regular_file())
        {
            continue;
        }

        const fs::path path = entry.path();
        if (!EqualsIgnoreCaseAscii(path.extension().string(), ".glb") || !EqualsIgnoreCaseAscii(path.stem().string(), stem) || !IsGlbFile(path))
        {
            continue;
        }

        outGlbPath = path;
        return true;
    }

    return false;
}

fs::path FindRepoRoot(const fs::path& executablePath)
{
#ifdef ISKUR_ROOT
    const fs::path configuredRoot = fs::path(ISKUR_ROOT);
    if (!configuredRoot.empty() && fs::exists(configuredRoot / "data"))
    {
        return configuredRoot;
    }
#endif

    const fs::path workingDirectory = fs::current_path();
    if (fs::exists(workingDirectory / "data"))
    {
        return workingDirectory;
    }

    fs::path current = executablePath.has_filename() ? executablePath.parent_path() : executablePath;
    for (i32 i = 0; i < 5 && !current.empty(); ++i)
    {
        if (fs::exists(current / "data"))
        {
            return current;
        }
        current = current.parent_path();
    }

    return workingDirectory;
}

void CreateOutputDirectory(const fs::path& outputRoot)
{
    if (fs::exists(outputRoot))
    {
        return;
    }

    std::error_code error;
    fs::create_directories(outputRoot, error);
    if (error)
    {
        ScenePackerFatal("Failed to create output directory");
    }
}

void PrintUsage()
{
    std::println("IskurScenePacker\nUsage:\n  IskurScenePacker --scene <scene> [--fast]\n  IskurScenePacker --all [--fast]");
}
} // namespace

int main(int argc, char** argv)
{
    const auto startTime = std::chrono::steady_clock::now();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    fs::path sceneName;
    bool processAll = false;
    bool fastCompress = false;

    for (i32 i = 1; i < argc; ++i)
    {
        const String argument = ToLowerAscii(argv[i]);
        if ((argument == "-i" || argument == "--scene") && i + 1 < argc)
        {
            sceneName = argv[++i];
        }
        else if (argument == "--fast")
        {
            fastCompress = true;
        }
        else if (argument == "--all")
        {
            processAll = true;
        }
        else
        {
            std::println("Error: Unknown command-line argument '{}'", argument);
            std::exit(EXIT_FAILURE);
        }
    }

    const fs::path repoRoot = FindRepoRoot(fs::path(argv[0]));
    const fs::path sourceRoot = repoRoot / "data" / "scenes" / "sources";
    const fs::path outputRoot = repoRoot / "data" / "scenes";
    ScenePackerRequire(fs::exists(sourceRoot) && fs::is_directory(sourceRoot), "Sources directory must exist");
    CreateOutputDirectory(outputRoot);

    if (processAll)
    {
        i32 total = 0;
        i32 packed = 0;
        i32 skipped = 0;
        for (const fs::directory_entry& entry : fs::directory_iterator(sourceRoot))
        {
            if (!entry.is_regular_file() || !EqualsIgnoreCaseAscii(entry.path().extension().string(), ".glb"))
            {
                continue;
            }

            const String stem = entry.path().stem().string();
            if (!IsGlbFile(entry.path()))
            {
                std::println("[skip] {} (not GLB)", stem);
                ++skipped;
                continue;
            }

            std::println("=== {} ===", stem);
            ++total;
            WriteIskurScene(entry.path(), outputRoot / (stem + PACK_FILE_EXTENSION), fastCompress);
            ++packed;
        }
        std::println("All-scenes: total={}, ok={}, skipped={} (fast={})", total, packed, skipped, fastCompress ? "yes" : "no");
    }
    else
    {
        if (sceneName.empty())
        {
            PrintUsage();
            ScenePackerFatal("No scene specified; use --scene <name> or --all");
        }

        fs::path glbPath;
        if (!ResolveSceneSourcePath(sourceRoot, sceneName.string(), glbPath))
        {
            ScenePackerFatal("Scene source GLB not found (case-insensitive) in data/scenes/sources");
        }

        WriteIskurScene(glbPath, outputRoot / (glbPath.stem().string() + PACK_FILE_EXTENSION), fastCompress);
    }

    CoUninitialize();

    const auto endTime = std::chrono::steady_clock::now();
    std::println("Total time: {:.3f} s", std::chrono::duration<f64>(endTime - startTime).count());
    return 0;
}
