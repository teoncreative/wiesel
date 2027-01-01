
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include <format>
#include <print>

#include "w_pch.h"

namespace wiesel {

// https://github.com/TheCherno/Hazel/blob/e4b0493999206bd2c3ff9d30fa333bcf81f313c8/Hazel/src/Hazel/Debug/Instrumentor.h#L207
// Resolve which function signature macro will be used. Note that this only
// is resolved when the (pre)compiler starts, so the syntax highlighting
// could mark the wrong one in your editor!
#if defined(__GNUC__) || (defined(__MWERKS__) && (__MWERKS__ >= 0x3000)) || \
    (defined(__ICC) && (__ICC >= 600)) || defined(__ghs__)
#define WIESEL_FUNC_SIG __PRETTY_FUNCTION__
#elif defined(__DMC__) && (__DMC__ >= 0x810)
WIESEL_FUNC_SIG
#define WIESEL_FUNC_SIG __PRETTY_FUNCTION__
#elif (defined(__FUNCSIG__) || (_MSC_VER))
#define WIESEL_FUNC_SIG __FUNCSIG__
#elif (defined(__INTEL_COMPILER) && (__INTEL_COMPILER >= 600)) || \
    (defined(__IBMCPP__) && (__IBMCPP__ >= 500))
#define WIESEL_FUNC_SIG __FUNCTION__
#elif defined(__BORLANDC__) && (__BORLANDC__ >= 0x550)
#define WIESEL_FUNC_SIG __FUNC__
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901)
#define WIESEL_FUNC_SIG __func__
#elif defined(__cplusplus) && (__cplusplus >= 201103)
#define WIESEL_FUNC_SIG __func__
#else
#define WIESEL_FUNC_SIG "WIESEL_FUNC_SIG unknown!"
#endif

#define LOG_LEVEL_DEBUG 0
#define LOG_LEVEL_INFO 1
#define LOG_LEVEL_WARN 2
#define LOG_LEVEL_ERROR 3
#define LOG_LEVEL_NONE 4

#ifdef DEBUG
#define LOG_LEVEL LOG_LEVEL_DEBUG
#else
#define LOG_LEVEL LOG_LEVEL_INFO
#endif

// We might want to replace this with a library instead perhaps

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

// Writes to a file as well as the console.
//
// This matters more than it looks: a release build on Windows reopens stdout
// and stderr on NUL unless --enable-stdio is passed, so without a file sink
// every log line on the ship platform goes nowhere, including the crash dump
// Mono prints when it catches a fatal signal. A player reporting "it crashed"
// leaves nothing behind to read.
class Logger {
 public:
  // Starts writing to `path`, creating parent directories. Any earlier file is
  // closed. Lines logged before this are console-only; there is nowhere to put
  // them yet. The files of the last starts stay, see KeepOldFiles.
  static bool OpenFile(const std::filesystem::path& path);

  // Renames what earlier starts left at `path`, so that a new file can begin:
  // "x.log" becomes "x.1.log", that one "x.2.log", and the oldest goes.
  static void KeepOldFiles(const std::filesystem::path& path);

  // Flushes and closes. Safe to call when no file is open.
  static void CloseFile();

  // Pushes buffered lines to disk. Called automatically after every warning
  // and error, on the assumption that whatever follows them may be a crash.
  static void Flush();

  // For finding out what a program did last. Slow, so off by default.
  static void SetFlushEveryLine(bool enabled);

  static bool HasFile();

  // Mirrors console output into the file too. On by default; turning it off
  // is for tests that want a quiet run.
  static void SetConsoleEnabled(bool enabled);
};

namespace detail {

// One place that formats and fans out, rather than four macros each carrying
// their own copy of the escape codes.
void LogLine(LogLevel level, const char* func, std::string_view message);

}  // namespace detail

#define WIESEL_LOG(level, ...) \
  ::wiesel::detail::LogLine(level, WIESEL_FUNC_SIG, std::format(__VA_ARGS__))

#if LOG_LEVEL <= LOG_LEVEL_DEBUG
#define LOG_DEBUG(...) WIESEL_LOG(::wiesel::LogLevel::Debug, __VA_ARGS__)
#else
#define LOG_DEBUG(...)
#endif

#if LOG_LEVEL <= LOG_LEVEL_INFO
#define LOG_INFO(...) WIESEL_LOG(::wiesel::LogLevel::Info, __VA_ARGS__)
#else
#define LOG_INFO(...)
#endif

#if LOG_LEVEL <= LOG_LEVEL_WARN
#define LOG_WARN(...) WIESEL_LOG(::wiesel::LogLevel::Warn, __VA_ARGS__)
#else
#define LOG_WARN(...)
#endif

#if LOG_LEVEL <= LOG_LEVEL_ERROR
#define LOG_ERROR(...) WIESEL_LOG(::wiesel::LogLevel::Error, __VA_ARGS__)
#else
#define LOG_ERROR(...)
#endif

}  // namespace wiesel
