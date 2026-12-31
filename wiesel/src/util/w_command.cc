//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_command.h"

#include "util/w_logger.h"
#include "w_application.h"
#include "w_engine.h"

namespace wiesel {

static std::unique_ptr<DeveloperConsole> console_;

std::string CommandKey(std::string_view name) {
  std::string key;
  key.reserve(name.size());
  for (size_t i = 0; i < name.size(); i++) {
    const std::string_view letter = name.substr(i, 2);
    if (letter == "\xC4\xB0" || letter == "\xC4\xB1") {
      key += 'i';
      i++;
    } else if (name[i] >= 'A' && name[i] <= 'Z') {
      key += static_cast<char>(name[i] - 'A' + 'a');
    } else {
      key += name[i];
    }
  }
  return key;
}

void DeveloperConsole::Init() {
  console_ = std::make_unique<DeveloperConsole>();
}

void DeveloperConsole::Cleanup() {
  console_ = nullptr;
}

DeveloperConsole& DeveloperConsole::Get() {
  return *console_;
}

DeveloperConsole::DeveloperConsole() {
  Register("help", "List all available commands",
           [this](const CommandContext&) {
             LogInfo("Available commands:");
             for (const auto& [name, entry] : commands_) {
               std::string line = "  " + name + " - " + entry.description;
               if (entry.flags & kCommandHostOnly) {
                 line += " (host only)";
               }
               if (entry.flags & kCommandCheat) {
                 line += " (cheat)";
               }
               LogInfo(line);
             }
           });

  Register("clear", "Clear console output",
           [this](const CommandContext&) { Clear(); });

  Register(
      "ws_cheats", "Allow commands that are cheats",
      Params::Make(Params::Bool("on", true)),
      [this](const CommandContext& ctx) {
        SetCheats(ctx.Bool("on", true));
        LogInfo(cheats_ ? "Cheats are on" : "Cheats are off");
      },
      kCommandHostOnly);
}

void DeveloperConsole::Register(const std::string& name,
                                const std::string& description,
                                std::vector<Param> params,
                                CommandCallback callback,
                                uint8_t flags) {
  std::lock_guard lock(mutex_);
  commands_[name] = CommandEntry{name, description, std::move(params),
                                 std::move(callback), flags};
}

void DeveloperConsole::Unregister(const std::string& name) {
  std::lock_guard lock(mutex_);
  commands_.erase(name);
}

const CommandEntry* DeveloperConsole::Find(const std::string& name) const {
  auto it = commands_.find(name);
  return (it == commands_.end()) ? nullptr : &it->second;
}

void DeveloperConsole::Execute(const std::string& command_line) {
  auto tokens = CommandParser::Tokenize(command_line);
  if (tokens.empty()) {
    return;
  }

  Log(ConsoleLogLevel::UserInput, command_line);

  const std::string cmd_name = tokens[0];
  CommandEntry entry_copy;
  bool found = false;
  {
    std::lock_guard lock(mutex_);
    auto it = commands_.find(cmd_name);
    if (it != commands_.end()) {
      entry_copy = it->second;
      found = true;
    }
  }
  // Log without holding the mutex - Log() takes it itself and we'd
  // otherwise deadlock on std::mutex (non-recursive).
  if (!found) {
    LogError("Unknown command: " + cmd_name);
    return;
  }

  if ((entry_copy.flags & kCommandHostOnly) && is_guest_ && is_guest_()) {
    LogError("Only the host can use '" + cmd_name + "'.");
    return;
  }
  if ((entry_copy.flags & kCommandCheat) && !cheats_) {
    LogError("'" + cmd_name + "' is a cheat, the host has to run 'ws_cheats' " +
             "first.");
    return;
  }

  auto parsed = CommandParser::ParseArgs(entry_copy.params, tokens, 1);
  if (!parsed.ok) {
    LogError("Command '" + cmd_name + "': " + parsed.error);
    return;
  }

  try {
    entry_copy.callback(parsed.context);
  } catch (const std::exception& e) {
    LogError("Command '" + cmd_name + "' failed: " + e.what());
  }
}

void DeveloperConsole::Log(ConsoleLogLevel level, const std::string& message,
                           std::string stack_trace) {
  switch (level) {
    case ConsoleLogLevel::UserInput:
      LOG_INFO("> {}", message);
      break;
    case ConsoleLogLevel::Info:
      LOG_INFO("{}", message);
      break;
    case ConsoleLogLevel::Warning:
      LOG_WARN("{}", message);
      break;
    case ConsoleLogLevel::Error:
      LOG_ERROR("{}", message);
      break;
  }

  // The trace used to reach the editor console and nowhere else, which meant a
  // script exception in a headless run or a shipped build lost its stack. The
  // log is the only place a player's crash leaves anything behind, so it goes
  // there too.
  if (!stack_trace.empty()) {
    LOG_ERROR("{}", stack_trace);
  }

  std::lock_guard lock(mutex_);
  log_.push_back({level, message, std::move(stack_trace)});
  // Many at once, since the rest has to move up.
  if (log_.size() > kMaxLines) {
    log_.erase(log_.begin(), log_.begin() + kMaxLines / 5);
  }
}

void DeveloperConsole::Clear() {
  std::lock_guard lock(mutex_);
  log_.clear();
}

}  // namespace wiesel
