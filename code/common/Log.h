// Iskur Engine
// Copyright (c) 2025-2026 Tristan Marrec
// SPDX-License-Identifier: MIT

#pragma once

#include <Windows.h>

#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <utility>

#include "Types.h"

inline const std::filesystem::path& IE_GetLogFilePath()
{
    static const std::filesystem::path path = [] {
        std::filesystem::path basePath;

        char* localAppData = nullptr;
        size_t localAppDataLen = 0;
        if (_dupenv_s(&localAppData, &localAppDataLen, "LOCALAPPDATA") == 0 && localAppData != nullptr && localAppDataLen > 1)
        {
            basePath = localAppData;
        }
        std::free(localAppData);

        if (basePath.empty())
        {
            std::error_code ec;
            basePath = std::filesystem::current_path(ec);
            if (ec)
            {
                basePath = ".";
            }
        }

        return basePath / "IskurEngine" / "IskurEngine.log";
    }();
    return path;
}

inline void IE_AppendLogFile(const String& msg)
{
    static std::mutex mutex;
    std::lock_guard lock(mutex);

    const std::filesystem::path& path = IE_GetLogFilePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream file(path, std::ios::out | std::ios::app | std::ios::binary);
    if (file)
    {
        file << msg;
    }
}

inline void IE_ResetLogFile()
{
    static std::mutex mutex;
    std::lock_guard lock(mutex);

    const std::filesystem::path& path = IE_GetLogFilePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    std::ofstream file(path, std::ios::out | std::ios::trunc | std::ios::binary);
    if (file)
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        file << std::format("IskurEngine log started {:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    }
}

inline void IE_LogNoNewline(const String& msg)
{
    OutputDebugStringA(msg.c_str());
    IE_AppendLogFile(msg);
}

template <typename... Args> inline void IE_LogNoNewline(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogNoNewline(std::format(fmt, std::forward<Args>(args)...));
}

inline String IE_BuildLogPrefix(const char* tag)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    return std::format("[{:02}:{:02}:{:02}.{:03}][{}]", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, tag);
}

inline void IE_LogTagged(const char* tag, const String& msg)
{
    const String prefix = IE_BuildLogPrefix(tag);
    String line = prefix;
    if (!msg.empty() && msg.front() != '[')
    {
        line += " ";
    }
    line += msg;
    line += "\n";
    IE_LogNoNewline(line);
}

template <typename... Args> inline void IE_LogTagged(const char* tag, std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged(tag, std::format(fmt, std::forward<Args>(args)...));
}

inline void IE_LogDebug(const String& msg)
{
    IE_LogTagged("DEBUG", msg);
}

template <typename... Args> inline void IE_LogDebug(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged("DEBUG", fmt, std::forward<Args>(args)...);
}

inline void IE_LogInfo(const String& msg)
{
    IE_LogTagged("INFO", msg);
}

template <typename... Args> inline void IE_LogInfo(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged("INFO", fmt, std::forward<Args>(args)...);
}

inline void IE_LogWarn(const String& msg)
{
    IE_LogTagged("WARN", msg);
}

template <typename... Args> inline void IE_LogWarn(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged("WARN", fmt, std::forward<Args>(args)...);
}

inline void IE_LogError(const String& msg)
{
    IE_LogTagged("ERROR", msg);
}

template <typename... Args> inline void IE_LogError(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged("ERROR", fmt, std::forward<Args>(args)...);
}

inline void IE_LogFatal(const String& msg)
{
    IE_LogTagged("FATAL", msg);
}

template <typename... Args> inline void IE_LogFatal(std::format_string<Args...> fmt, Args&&... args)
{
    IE_LogTagged("FATAL", fmt, std::forward<Args>(args)...);
}
