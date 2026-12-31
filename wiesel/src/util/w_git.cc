
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_git.h"

#include <fstream>
#include <sstream>

#include "mono_compiler.h"

namespace wiesel {

namespace {

std::string Quoted(const std::string& text) {
#ifdef WIN32
  return "\"" + text + "\"";
#else
  std::string quoted = "'";
  for (char c : text) {
    quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
  }
  return quoted + "'";
#endif
}

}  // namespace

std::string FindGitCommit(const std::filesystem::path& folder) {
  // Does not write to the repository, where somebody else may be at work.
  const std::string git =
      "git --no-optional-locks -C " + Quoted(folder.string()) + " ";
  const CommandResult head = RunCommand(git + "rev-parse --short HEAD");
  if (head.exit_code != 0) {
    return "";
  }
  // Warnings may stand around the answer.
  std::istringstream lines(head.output);
  std::string commit;
  for (std::string line; std::getline(lines, line);) {
    while (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.size() >= 4 &&
        line.find_first_not_of("0123456789abcdef") == std::string::npos) {
      commit = line;
    }
  }
  if (commit.empty()) {
    return "";
  }
  // One line per file, starting with two letters and a space.
  std::istringstream files(
      RunCommand(git + "status --porcelain -- .").output);
  for (std::string line; std::getline(files, line);) {
    if (line.size() > 3 && line[2] == ' ') {
      return commit + "+";
    }
  }
  return commit;
}

bool CreateGeneratedFolder(const std::filesystem::path& folder) {
  std::error_code error;
  std::filesystem::create_directories(folder, error);
  const std::filesystem::path ignore = folder / ".gitignore";
  if (!error && !std::filesystem::exists(ignore, error)) {
    std::ofstream(ignore) << "*\n";
  }
  return !error;
}

}  // namespace wiesel
