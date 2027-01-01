//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_logger.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <mutex>

namespace wiesel {

namespace {

struct LogState {
  std::mutex mutex;
  std::ofstream file;
  bool console_enabled = true;
  bool flush_every_line = false;
};

// Function-local so the logger works before and after static init of anything
// else. Logging runs from the asset thread pool and the network thread as
// well as the main one, hence the mutex.
LogState& State() {
  static LogState state;
  return state;
}

const char* LevelTag(LogLevel level) {
  switch (level) {
    case LogLevel::Debug:
      return "debug";
    case LogLevel::Info:
      return "info ";
    case LogLevel::Warn:
      return "warn ";
    case LogLevel::Error:
      return "error";
  }
  return "?????";
}

// Background colour for the tag, then the function name in magenta, then the
// message. Warnings and errors put the message itself in red.
const char* LevelConsoleFormat(LogLevel level) {
  switch (level) {
    case LogLevel::Debug:
      return "\x1b[44m[{}]\x1b[0m \x1b[35m{}: \x1b[0m{}\x1b[0m\n";
    case LogLevel::Info:
      return "\x1b[42m[{}]\x1b[0m \x1b[35m{}: \x1b[0m{}\x1b[0m\n";
    case LogLevel::Warn:
    case LogLevel::Error:
      return "\x1b[41m[{}]\x1b[0m \x1b[35m{}: \x1b[31m{}\x1b[0m\n";
  }
  return "[{}] {}: {}\n";
}

// Wall-clock time to millisecond resolution. Coarser would make it hard to
// tell ordering apart on a busy frame; finer is noise in a log a human reads.
std::string Timestamp() {
  using namespace std::chrono;
  auto now = system_clock::now();
  auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
  std::time_t t = system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  return std::format("{:02}:{:02}:{:02}.{:03}", tm.tm_hour, tm.tm_min,
                     tm.tm_sec, static_cast<int>(ms.count()));
}

}  // namespace

void Logger::KeepOldFiles(const std::filesystem::path& path) {
  constexpr int kOldFiles = 5;
  const auto numbered = [&path](int number) {
    std::filesystem::path name = path.stem();
    name += std::format(".{}", number);
    name += path.extension();
    return path.parent_path() / name;
  };
  // What cannot be renamed is overwritten, a log is not worth an error.
  std::error_code error;
  for (int number = kOldFiles - 1; number >= 1; number--) {
    std::filesystem::rename(numbered(number), numbered(number + 1), error);
  }
  std::filesystem::rename(path, numbered(1), error);
}

bool Logger::OpenFile(const std::filesystem::path& path) {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);

  if (state.file.is_open()) {
    state.file.flush();
    state.file.close();
  }

  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }

  KeepOldFiles(path);
  state.file.open(path, std::ios::out | std::ios::trunc);
  return state.file.is_open();
}

void Logger::CloseFile() {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);
  if (state.file.is_open()) {
    state.file.flush();
    state.file.close();
  }
}

void Logger::Flush() {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);
  if (state.file.is_open()) {
    state.file.flush();
  }
}

void Logger::SetFlushEveryLine(bool enabled) {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);
  state.flush_every_line = enabled;
}

bool Logger::HasFile() {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);
  return state.file.is_open();
}

void Logger::SetConsoleEnabled(bool enabled) {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);
  state.console_enabled = enabled;
}

namespace detail {

void LogLine(LogLevel level, const char* func, std::string_view message) {
  LogState& state = State();
  std::scoped_lock lock(state.mutex);

  if (state.console_enabled) {
    // vformat rather than print, because the format string is chosen at
    // runtime from the level and print requires a compile-time one.
    std::string_view tag = LevelTag(level);
    std::string_view func_view = func;
    std::string line = std::vformat(
        LevelConsoleFormat(level),
        std::make_format_args(tag, func_view, message));
    std::fputs(line.c_str(), stdout);
    // like the file below, for when the console is one or a pipe
    if (level >= LogLevel::Warn) {
      std::fflush(stdout);
    }
  }

  if (state.file.is_open()) {
    // No escape codes in the file: it is read in a text editor or pasted into
    // a bug report, and colour codes there are noise.
    state.file << Timestamp() << " [" << LevelTag(level) << "] " << func
               << ": " << message << '\n';

    // Anything at warn or above may be the last thing written before a crash,
    // so it goes to disk immediately rather than sitting in the buffer.
    if (level >= LogLevel::Warn || state.flush_every_line) {
      state.file.flush();
    }
  }
}

}  // namespace detail

}  // namespace wiesel
