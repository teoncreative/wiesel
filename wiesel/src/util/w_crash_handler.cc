//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// Everything that runs after a fatal signal has to be async-signal-safe. That
// rules out malloc, printf, iostreams and std::string, which is why this file
// looks like C: fixed buffers, open/write/close, and backtrace_symbols_fd
// rather than backtrace_symbols (the latter allocates).
//
// Getting this wrong does not fail loudly. It deadlocks inside the allocator
// while the process is already dying, and the report never appears.
//

#include "util/w_crash_handler.h"

#include <cstring>

#include "util/w_logger.h"

#if defined(_WIN32)
#include <windows.h>

#include <dbghelp.h>
#else
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define WIESEL_HAVE_BACKTRACE 1
#endif
#endif

namespace wiesel {

namespace {

// Resolved at install time and left alone afterwards, so the handler only has
// to open a path rather than build one.
constexpr size_t kMaxPathLength = 1024;
char g_report_path[kMaxPathLength] = {};
bool g_installed = false;

#if !defined(_WIN32)
// The handlers that were in place before ours, which for a Mono process means
// Mono's. Chained to after the report is written so its managed stack trace
// still gets produced.
struct PreviousHandler {
  int signal_number;
  struct sigaction action;
};

constexpr int kHandledSignals[] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS};
constexpr size_t kHandledSignalCount =
    sizeof(kHandledSignals) / sizeof(kHandledSignals[0]);
PreviousHandler g_previous[kHandledSignalCount] = {};

// A stack overflow arrives as SIGSEGV on a stack that has no room left to run
// a handler, so the handler has to be given a stack of its own or that crash
// produces nothing. Deep recursion through a scene hierarchy or a script is a
// plausible enough way to get there to be worth covering.
constexpr size_t kAltStackSize = 64 * 1024;
char g_alt_stack[kAltStackSize];

const char* SignalName(int signal_number) {
  switch (signal_number) {
    case SIGSEGV:
      return "SIGSEGV (invalid memory access)";
    case SIGABRT:
      return "SIGABRT (abort)";
    case SIGFPE:
      return "SIGFPE (arithmetic error)";
    case SIGILL:
      return "SIGILL (illegal instruction)";
    case SIGBUS:
      return "SIGBUS (bus error)";
    default:
      return "unknown signal";
  }
}

// write() can return short. Looping is the difference between a truncated
// report and a complete one.
void WriteAll(int fd, const char* data, size_t length) {
  size_t written = 0;
  while (written < length) {
    ssize_t n = write(fd, data + written, length - written);
    if (n <= 0) {
      return;
    }
    written += static_cast<size_t>(n);
  }
}

void WriteString(int fd, const char* text) {
  WriteAll(fd, text, std::strlen(text));
}

void CrashSignalHandler(int signal_number, siginfo_t* info, void* context) {
  if (g_report_path[0] != '\0') {
    int fd = open(g_report_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      WriteString(fd, "Wiesel crash report\n");
      WriteString(fd, "signal: ");
      WriteString(fd, SignalName(signal_number));
      WriteString(fd, "\n\nnative stack:\n");

#ifdef WIESEL_HAVE_BACKTRACE
      // backtrace_symbols_fd writes straight to the descriptor without
      // allocating, unlike backtrace_symbols.
      void* frames[64];
      int count = backtrace(frames, 64);
      backtrace_symbols_fd(frames, count, fd);
#else
      WriteString(fd, "(no backtrace support on this platform)\n");
#endif

      // Demangling needs abi::__cxa_demangle, which allocates, so the names
      // above stay mangled and the reader gets told what to do about it.
      WriteString(fd,
                  "\nRun this file through c++filt to read the C++ names.\n"
                  "Frames shown as an offset resolve with: addr2line -f -C -e "
                  "<binary> <offset>\n"
                  "The managed stack, if any, follows on stdout from the "
                  "scripting runtime.\n");
      close(fd);
    }
  }

  // Hand over to whoever was here first, which is how Mono still gets to
  // print its managed stack. If there was no previous handler, restore the
  // default and re-raise so the process dies with the right status rather
  // than looping in this handler.
  for (size_t i = 0; i < kHandledSignalCount; i++) {
    if (g_previous[i].signal_number != signal_number) {
      continue;
    }
    const struct sigaction& previous = g_previous[i].action;
    if ((previous.sa_flags & SA_SIGINFO) != 0 && previous.sa_sigaction) {
      previous.sa_sigaction(signal_number, info, context);
      return;
    }
    if (previous.sa_handler != SIG_DFL && previous.sa_handler != SIG_IGN &&
        previous.sa_handler) {
      previous.sa_handler(signal_number);
      return;
    }
    break;
  }

  signal(signal_number, SIG_DFL);
  raise(signal_number);
}
#endif  // !_WIN32

}  // namespace

bool CrashHandler::Install(const std::filesystem::path& crash_dir) {
  std::error_code ec;
  std::filesystem::create_directories(crash_dir, ec);

  // One report per process. A crashed process does not crash twice, and a
  // fixed name means the handler never has to format a timestamp.
  std::filesystem::path path = crash_dir / "last_crash.txt";
  std::string path_string = path.string();
  if (path_string.size() + 1 > kMaxPathLength) {
    LOG_ERROR("Crash report path too long, crash reporting disabled: {}",
              path_string);
    return false;
  }
  std::memcpy(g_report_path, path_string.c_str(), path_string.size() + 1);

#if !defined(_WIN32)
  stack_t alt_stack = {};
  alt_stack.ss_sp = g_alt_stack;
  alt_stack.ss_size = kAltStackSize;
  alt_stack.ss_flags = 0;
  sigaltstack(&alt_stack, nullptr);

  struct sigaction action = {};
  action.sa_sigaction = CrashSignalHandler;
  action.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
  sigemptyset(&action.sa_mask);

  for (size_t i = 0; i < kHandledSignalCount; i++) {
    g_previous[i].signal_number = kHandledSignals[i];
    sigaction(kHandledSignals[i], &action, &g_previous[i].action);
  }
#endif

  g_installed = true;
  LOG_INFO("Crash reports will be written to {}", path_string);
  return true;
}

void CrashHandler::Uninstall() {
  if (!g_installed) {
    return;
  }
#if !defined(_WIN32)
  for (size_t i = 0; i < kHandledSignalCount; i++) {
    sigaction(g_previous[i].signal_number, &g_previous[i].action, nullptr);
  }
#endif
  g_installed = false;
  g_report_path[0] = '\0';
}

std::filesystem::path CrashHandler::ReportPath() {
  if (g_report_path[0] == '\0') {
    return {};
  }
  return std::filesystem::path(g_report_path);
}

bool CrashHandler::WriteTestReport() {
  if (g_report_path[0] == '\0') {
    return false;
  }
#if !defined(_WIN32)
  int fd = open(g_report_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    return false;
  }
  WriteString(fd, "Wiesel crash report\nsignal: (test, no crash)\n\n");
  WriteString(fd, "native stack:\n");
#ifdef WIESEL_HAVE_BACKTRACE
  void* frames[64];
  int count = backtrace(frames, 64);
  backtrace_symbols_fd(frames, count, fd);
#endif
  close(fd);
  return true;
#else
  return false;
#endif
}

}  // namespace wiesel
