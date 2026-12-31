
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "debug/w_console_window.h"

#include <imgui.h>

#include <algorithm>
#include <format>

#include "util/w_command.h"

namespace wiesel {

namespace {

ImVec4 ColorOf(ConsoleLogLevel level) {
  switch (level) {
    case ConsoleLogLevel::UserInput:
      return {0.55f, 0.8f, 1.0f, 1.0f};
    case ConsoleLogLevel::Warning:
      return {1.0f, 0.8f, 0.2f, 1.0f};
    case ConsoleLogLevel::Error:
      return {1.0f, 0.4f, 0.4f, 1.0f};
    default:
      return {0.85f, 0.85f, 0.85f, 1.0f};
  }
}

void Replace(ImGuiInputTextCallbackData* data, const std::string& text) {
  data->DeleteChars(0, data->BufTextLen);
  data->InsertChars(0, text.c_str());
}

// Completes the name of a command as far as it is clear, and lists what it
// could be when it is not.
void Complete(ImGuiInputTextCallbackData* data) {
  DeveloperConsole& console = DeveloperConsole::Get();
  const std::string typed(data->Buf, data->BufTextLen);
  std::vector<std::string> matches;
  for (const auto& [name, command] : console.GetCommands()) {
    if (name.starts_with(typed)) {
      matches.push_back(name);
    }
  }
  if (matches.empty()) {
    return;
  }
  // They are sorted, so what the first and the last share all of them do.
  const std::string& first = matches.front();
  const std::string& last = matches.back();
  const auto [end, other] = std::ranges::mismatch(first, last);
  const std::string shared(first.begin(), end);
  if (matches.size() == 1) {
    Replace(data, shared + " ");
  } else if (shared.size() > typed.size()) {
    Replace(data, shared);
  } else {
    for (const std::string& name : matches) {
      console.LogInfo(
          std::format("  {} - {}", name, console.Find(name)->description));
    }
  }
}

}  // namespace

void ConsoleWindow::Draw() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowSize({display.x * 0.6f, display.y * 0.45f},
                           ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos({display.x * 0.2f, display.y * 0.52f},
                          ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.92f);
  if (ImGui::Begin("Developer Console", nullptr,
                   ImGuiWindowFlags_NoCollapse)) {
    const float input_height = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("Log", {0, -input_height})) {
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 2});
      ImGui::PushTextWrapPos(0.0f);
      DeveloperConsole::Get().ReadLog([](const std::vector<ConsoleLine>& log) {
        for (const ConsoleLine& line : log) {
          ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(line.level));
          ImGui::TextUnformatted(line.text.c_str());
          ImGui::PopStyleColor();
          if (!line.stack_trace.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text,
                                  ImGui::GetStyleColorVec4(
                                      ImGuiCol_TextDisabled));
            ImGui::TextUnformatted(line.stack_trace.c_str());
            ImGui::PopStyleColor();
          }
        }
      });
      ImGui::PopTextWrapPos();
      ImGui::PopStyleVar();
      if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
      }
    }
    ImGui::EndChild();

    auto on_key = [](ImGuiInputTextCallbackData* data) {
      auto& window = *static_cast<ConsoleWindow*>(data->UserData);
      if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        Complete(data);
        return 0;
      }
      // Up from the new line is the newest of the old ones.
      const int count = static_cast<int>(window.history_.size());
      int& at = window.history_pos_;
      if (data->EventKey == ImGuiKey_UpArrow) {
        at = at == -1 ? count - 1 : std::max(at - 1, 0);
      } else if (at != -1) {
        at = at + 1 < count ? at + 1 : -1;
      }
      Replace(data, at == -1 ? "" : window.history_[at]);
      return 0;
    };
    ImGui::SetNextItemWidth(-1);
    if (focus_input_) {
      ImGui::SetKeyboardFocusHere();
      focus_input_ = false;
    }
    if (ImGui::InputTextWithHint(
            "##Command", "help", input_, sizeof(input_),
            ImGuiInputTextFlags_EnterReturnsTrue |
                ImGuiInputTextFlags_CallbackHistory |
                ImGuiInputTextFlags_CallbackCompletion,
            on_key, this)) {
      const std::string command = input_;
      input_[0] = '\0';
      history_pos_ = -1;
      focus_input_ = true;
      if (!command.empty()) {
        if (history_.empty() || history_.back() != command) {
          history_.push_back(command);
        }
        DeveloperConsole::Get().Execute(command);
      }
    }
  }
  ImGui::End();
}

}  // namespace wiesel
