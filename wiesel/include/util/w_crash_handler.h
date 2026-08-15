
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

#include "w_pch.h"

namespace wiesel {

// Writes a stack trace to a file when the process dies from a fatal signal.
//
// Why this exists: a release build on Windows sends stdout to NUL, so the
// crash dump Mono prints goes nowhere, and a player reporting "it crashed"
// leaves nothing behind. The log file covers what led up to it; this covers
// where it died.
//
// Install after the scripting runtime, not before. Mono installs its own
// handlers during init, and whichever is installed last runs first; this one
// writes its report and then chains to Mono's so the managed stack still gets
// produced.
class CrashHandler {
 public:
  // Reports land in `crash_dir`. The full path is resolved now rather than at
  // crash time, because building a filename needs allocation and formatting
  // that are not safe to run from a signal handler.
  static bool Install(const std::filesystem::path& crash_dir);

  // Puts the previous handlers back. Mostly for tests, which would otherwise
  // leave handlers pointing into a unloaded library.
  static void Uninstall();

  // Path reports will be written to, empty when not installed.
  static std::filesystem::path ReportPath();

  // Writes a report immediately, as though the process had crashed. For
  // checking the machinery works without having to crash on purpose.
  static bool WriteTestReport();
};

}  // namespace wiesel
