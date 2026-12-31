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

#include "util/w_command_parser.h"
#include "w_pch.h"

namespace wiesel {

enum class ConsoleLogLevel { UserInput, Info, Warning, Error };

struct ConsoleLine {
  ConsoleLogLevel level;
  std::string text;
  // Optional call-stack / context that the console panel renders below
  // the message in a selectable block when non-empty.
  std::string stack_trace;
};

using CommandCallback = std::function<void(const CommandContext&)>;

// Rules a command has in a game with others, to be combined with |. Commands of
// the engine that only the host may set start with ws_, for wiesel server.
enum CommandFlags : uint8_t {
  kCommandNoFlags = 0,
  // Changes the game for everybody, so whoever plays along on somebody
  // else's machine cannot run it.
  kCommandHostOnly = 1,
  // Only works while cheats are on, which is up to the host.
  kCommandCheat = 2,
};

struct CommandEntry {
  std::string name;
  std::string description;
  std::vector<Param> params;
  CommandCallback callback;
  uint8_t flags = kCommandNoFlags;  // CommandFlags
};

// A command name the way names are compared: in small letters whatever the
// language of the system, with the dotted and the dotless I of Turkish as i.
std::string CommandKey(std::string_view name);

struct CommandNameLess {
  bool operator()(std::string_view a, std::string_view b) const {
    return CommandKey(a) < CommandKey(b);
  }
};

using CommandMap = std::map<std::string, CommandEntry, CommandNameLess>;

class DeveloperConsole {
 public:
  DeveloperConsole();

  static void Init();
  static void Cleanup();
  static DeveloperConsole& Get();

  void Register(const std::string& name, const std::string& description,
                std::vector<Param> params, CommandCallback callback,
                uint8_t flags = kCommandNoFlags);
  void Register(const std::string& name, const std::string& description,
                CommandCallback callback) {
    Register(name, description, {}, std::move(callback));
  }
  void Unregister(const std::string& name);
  void Execute(const std::string& command_line);

  // Tells whether somebody else hosts the game that is played right now.
  void SetGuestCheck(std::function<bool()> is_guest) {
    is_guest_ = std::move(is_guest);
  }

  // The switch for commands with kCommandCheat. The host sets it with
  // "ws_cheats", and clients of a server get it from there.
  void SetCheats(bool enabled) {
    cheats_ = enabled;
    cheats_used_ = cheats_used_ || enabled;
  }
  bool cheats() const { return cheats_; }
  // Whether they were on at any time since the last ResetCheats.
  bool cheats_used() const { return cheats_used_; }
  // For the start of a new game.
  void ResetCheats() {
    cheats_ = false;
    cheats_used_ = false;
  }

  // Lookup for autocomplete / help UIs.
  const CommandEntry* Find(const std::string& name) const;

  void Log(ConsoleLogLevel level, const std::string& message,
           std::string stack_trace = "");

  void LogInfo(const std::string& message, std::string stack_trace = "") {
    Log(ConsoleLogLevel::Info, message, std::move(stack_trace));
  }
  void LogWarning(const std::string& message,
                  std::string stack_trace = "") {
    Log(ConsoleLogLevel::Warning, message, std::move(stack_trace));
  }
  void LogError(const std::string& message, std::string stack_trace = "") {
    Log(ConsoleLogLevel::Error, message, std::move(stack_trace));
  }

  void Clear();

  // What is over this is forgotten, oldest first.
  static constexpr size_t kMaxLines = 5000;

  // Calls fn with all lines while nobody can add one, so it must not log.
  template <typename Fn>
  void ReadLog(Fn&& fn) {
    std::lock_guard lock(mutex_);
    fn(std::as_const(log_));
  }
  // Thread-safe snapshot - callers that iterate across a frame should
  // use this so background threads pushing new lines can't invalidate
  // the iterator mid-read.
  std::vector<ConsoleLine> SnapshotLog() {
    std::lock_guard lock(mutex_);
    return log_;
  }
  const CommandMap& GetCommands() const {
    return commands_;
  }

 private:
  CommandMap commands_;
  std::vector<ConsoleLine> log_;
  std::function<bool()> is_guest_;
  bool cheats_ = false;
  bool cheats_used_ = false;
  std::mutex mutex_;
};

// The commands of the engine itself. Exported games do without them, some would
// be cheats.
void RegisterEngineCommands(DeveloperConsole& console);

#define DCON_LOG_INFO(...) \
  ::wiesel::DeveloperConsole::Get().LogInfo(std::format(__VA_ARGS__))
#define DCON_LOG_WARN(...) \
  ::wiesel::DeveloperConsole::Get().LogWarning(std::format(__VA_ARGS__))
#define DCON_LOG_ERROR(...) \
  ::wiesel::DeveloperConsole::Get().LogError(std::format(__VA_ARGS__))

}  // namespace wiesel
