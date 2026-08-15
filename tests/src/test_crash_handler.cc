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
// The only honest way to test a crash handler is to crash, so these fork and
// let the child die. Anything checked in-process would be testing a different
// code path than the one that runs for real.
//

#include <filesystem>
#include <fstream>
#include <sstream>

#include "util/w_crash_handler.h"
#include "w_test.h"

#if !defined(_WIN32)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace wiesel;
using namespace wiesel::test;

namespace {

std::filesystem::path TempCrashDir(const char* name) {
  std::filesystem::path dir =
      std::filesystem::temp_directory_path() / "wiesel_crash_test" / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  return dir;
}

std::string ReadWhole(const std::filesystem::path& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    return {};
  }
  std::ostringstream out;
  out << file.rdbuf();
  return out.str();
}

}  // namespace

WIESEL_TEST(CrashHandlerWritesTestReport) {
  std::filesystem::path dir = TempCrashDir("test_report");
  EXPECT_TRUE(CrashHandler::Install(dir));
  EXPECT_TRUE(CrashHandler::WriteTestReport());

  std::string contents = ReadWhole(CrashHandler::ReportPath());
  CrashHandler::Uninstall();

  EXPECT_TRUE(contents.find("Wiesel crash report") != std::string::npos);
  EXPECT_TRUE(contents.find("native stack:") != std::string::npos);
}

WIESEL_TEST(CrashHandlerReportPathEmptyWhenNotInstalled) {
  CrashHandler::Uninstall();
  EXPECT_TRUE(CrashHandler::ReportPath().empty());
  EXPECT_TRUE(!CrashHandler::WriteTestReport());
}

#if !defined(_WIN32)

// A fatal signal must leave a report behind and still kill the process. Getting
// only one of those is a real failure mode: swallowing the signal turns a crash
// into a hang, and writing nothing is the situation this handler exists to fix.
WIESEL_TEST(CrashHandlerWritesReportOnFatalSignal) {
  std::filesystem::path dir = TempCrashDir("fatal_signal");
  std::filesystem::path report = dir / "last_crash.txt";

  pid_t pid = fork();
  EXPECT_TRUE(pid >= 0);

  if (pid == 0) {
    CrashHandler::Install(dir);
    raise(SIGSEGV);
    // Reaching here means the handler swallowed the signal, which is a bug.
    _exit(0);
  }

  int status = 0;
  waitpid(pid, &status, 0);

  EXPECT_TRUE(WIFSIGNALED(status));
  EXPECT_TRUE(WTERMSIG(status) == SIGSEGV);
  EXPECT_TRUE(std::filesystem::exists(report));

  std::string contents = ReadWhole(report);
  EXPECT_TRUE(contents.find("SIGSEGV") != std::string::npos);
  EXPECT_TRUE(contents.find("native stack:") != std::string::npos);
}

// The handler is meant to run first and hand over, not replace. This stands in
// for Mono's handler, which is what actually sits underneath in a real build.
WIESEL_TEST(CrashHandlerChainsToPreviousHandler) {
  std::filesystem::path dir = TempCrashDir("chaining");

  int pipe_fds[2];
  EXPECT_TRUE(pipe(pipe_fds) == 0);

  pid_t pid = fork();
  EXPECT_TRUE(pid >= 0);

  if (pid == 0) {
    close(pipe_fds[0]);
    static int s_write_fd = pipe_fds[1];

    struct sigaction previous = {};
    previous.sa_handler = [](int) {
      write(s_write_fd, "chained", 7);
      _exit(42);
    };
    sigemptyset(&previous.sa_mask);
    sigaction(SIGABRT, &previous, nullptr);

    CrashHandler::Install(dir);
    raise(SIGABRT);
    _exit(0);
  }

  close(pipe_fds[1]);
  char buffer[16] = {};
  ssize_t read_count = read(pipe_fds[0], buffer, sizeof(buffer) - 1);
  close(pipe_fds[0]);

  int status = 0;
  waitpid(pid, &status, 0);

  EXPECT_TRUE(read_count == 7);
  EXPECT_TRUE(std::string(buffer) == "chained");
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_TRUE(WEXITSTATUS(status) == 42);

  // The report has to be written before the handover, not after.
  EXPECT_TRUE(std::filesystem::exists(dir / "last_crash.txt"));
  std::string contents = ReadWhole(dir / "last_crash.txt");
  EXPECT_TRUE(contents.find("SIGABRT") != std::string::npos);
}

#endif  // !_WIN32
