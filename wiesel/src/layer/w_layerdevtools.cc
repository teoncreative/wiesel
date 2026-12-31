
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "layer/w_layerdevtools.h"

#include <imgui.h>

#include <chrono>
#include <format>

#include "debug/w_profile_scope.h"
#include "events/w_keyevents.h"
#include "game/w_game_info.h"
#include "input/w_input.h"
#include "rendering/w_gpu_timer.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene_manager.h"
#include "util/w_build_info.h"
#include "util/w_command.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// The one below Escape, which also types something.
constexpr KeyCode kConsoleKey = KeyGraveAccent;
constexpr KeyCode kOtherConsoleKey = KeyF7;
constexpr KeyCode kProfilerKey = KeyF6;
constexpr KeyCode kSaveKey = KeyF10;

// What somebody has to know to make sense of the numbers.
std::string DescribeRun() {
  const std::shared_ptr<GameInfo> game = Engine::game_info();
  std::string commit = Engine::game_source().commit;
  if (commit.empty()) {
    commit = "unknown";
  }
  const Renderer& renderer = *Engine::renderer();
  const RendererOptions& options = Engine::renderer()->options();
  const WindowSize& window = Engine::app().GetWindowSize();
  int views = 0;
  for (const std::unique_ptr<Scene>& scene :
       Engine::scene_manager().GetLoadedScenes()) {
    for (auto [entity, camera] :
         scene->GetRegistry().view<CameraComponent>().each()) {
      views += camera.enabled ? 1 : 0;
    }
  }
  return std::format(
      "{} {}, commit {}\n"
      "Engine commit {} ({}), built {} UTC\n"
      "{}, {}x{}, scene at {:.2f}, {} views, vsync {}\n",
      game->name, game->version, commit, kBuildInfo.commit, kBuildInfo.branch, kBuildInfo.time,
      renderer.GetPhysicalDeviceProperties().deviceName, window.width,
      window.height, static_cast<float>(options.render_scale), views,
      static_cast<bool>(options.vsync) ? "on" : "off");
}

}  // namespace

void DeveloperToolsLayer::OnAttach() {
  DeveloperConsole& console = DeveloperConsole::Get();
  console.Register(
      "profiler", "Show the profiler (0 = off, 1 = summary, 2 = breakdown)",
      Params::Make(Params::Int("view", 2)), [this](const CommandContext& ctx) {
        if (!Engine::developer_tools().profiler) {
          DeveloperConsole::Get().LogError("This game does not allow it.");
          return;
        }
        SetProfilerMode(static_cast<ProfilerMode>(
            std::clamp(ctx.Int("view", 2), 0,
                       static_cast<int>(ProfilerMode::kCount) - 1)));
      });
  console.Register("profiler_save",
                   "Write the last seconds of the profiler to a file",
                   [this](const CommandContext&) { SaveProfile(); });
}

void DeveloperToolsLayer::OnDetach() {
  DeveloperConsole::Get().Unregister("profiler");
  DeveloperConsole::Get().Unregister("profiler_save");
  if (imgui_) {
    imgui_->OnDetach();
    imgui_ = nullptr;
  }
}

void DeveloperToolsLayer::OnUpdate(float_t delta_time) {
  const DeveloperToolsSettings& allowed = Engine::developer_tools();
  if (console_open_ && !allowed.console) {
    OpenConsole(false);
  }
  if (profiler_mode_ != ProfilerMode::kClosed && !allowed.profiler) {
    SetProfilerMode(ProfilerMode::kClosed);
  }
  const bool visible =
      console_open_ || profiler_mode_ != ProfilerMode::kClosed;
  if (visible && !imgui_ && Engine::renderer()) {
    imgui_ = std::make_unique<ImGuiLayer>(ImGuiLayer::Purpose::kOverlay);
    imgui_->OnAttach();
  }
  if (console_open_) {
    // Again every frame, since the game may set it at any time.
    HoldCursor(true);
  }
}

bool DeveloperToolsLayer::OnKeyPressed(KeyCode key) {
  const DeveloperToolsSettings& allowed = Engine::developer_tools();
  if ((key == kConsoleKey || key == kOtherConsoleKey) && allowed.console) {
    OpenConsole(!console_open_);
    ignore_text_ = key == kConsoleKey;
    return true;
  }
  if (key == kProfilerKey && allowed.profiler) {
    SetProfilerMode(static_cast<ProfilerMode>(
        (static_cast<int>(profiler_mode_) + 1) %
        static_cast<int>(ProfilerMode::kCount)));
    return true;
  }
  if (key == kSaveKey && profiler_mode_ != ProfilerMode::kClosed) {
    SaveProfile();
    return true;
  }
  return false;
}

void DeveloperToolsLayer::OnEvent(Event& event) {
  if (imgui_) {
    imgui_->OnEvent(event);
  }
  EventDispatcher dispatcher(event);
  dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& pressed) {
    return !pressed.IsRepeat() && OnKeyPressed(pressed.GetKeyCode());
  });
  dispatcher.Dispatch<KeyReleasedEvent>([this](KeyReleasedEvent& released) {
    if (released.GetKeyCode() == kConsoleKey) {
      ignore_text_ = false;
    }
    return false;
  });
  dispatcher.Dispatch<TextTypedEvent>(
      [this](TextTypedEvent&) { return ignore_text_; });
  // The game must not play along with what is typed.
  if (console_open_ && (event.IsInCategory(kEventCategoryKeyboard) ||
                        event.IsInCategory(kEventCategoryMouse))) {
    event.handled_ = true;
  }
}

void DeveloperToolsLayer::OpenConsole(bool open) {
  console_open_ = open;
  Engine::input().SetCaptured(open);
  HoldCursor(open);
  if (open) {
    console_.Focus();
  }
}

void DeveloperToolsLayer::HoldCursor(bool hold) {
  AppWindow& window = *Engine::window();
  if (hold) {
    if (!holds_cursor_ || window.GetCursorMode() != CursorModeNormal) {
      game_cursor_ = window.GetCursorMode();
      game_capture_ = window.GetCursorCaptureSource();
      window.SetCursorMode(CursorModeNormal);
      window.SetCursorCaptureSource(CursorCaptureSource::None);
    }
  } else if (holds_cursor_) {
    window.SetCursorMode(game_cursor_);
    window.SetCursorCaptureSource(game_capture_);
  }
  holds_cursor_ = hold;
}

void DeveloperToolsLayer::SetProfilerMode(ProfilerMode mode) {
  profiler_mode_ = mode;
  Engine::profiler().SetEnabled(mode != ProfilerMode::kClosed);
}

void DeveloperToolsLayer::SaveProfile() {
  if (Engine::profiler().history().empty()) {
    DeveloperConsole::Get().LogWarning(
        "Nothing was measured, the profiler has to be open.");
    return;
  }
  const auto now = std::chrono::floor<std::chrono::seconds>(
      std::chrono::system_clock::now());
  const std::string path =
      std::format("{}profiles/{:%Y-%m-%d_%H-%M-%S}.txt",
                  VirtualFileSystem::kUserMount, now);
  const bool saved = Engine::vfs()->WriteUserFile(
      path, std::format("{:%Y-%m-%d %H:%M:%S} UTC\n{}\n{}", now, DescribeRun(),
                        Engine::profiler().Report()));
  if (!saved) {
    DeveloperConsole::Get().LogError("Could not write " + path);
    return;
  }
  const std::filesystem::path file =
      Engine::vfs()->GetPhysicalPath(path).value_or(path);
  DeveloperConsole::Get().LogInfo("Wrote " + file.string());
  message_ = "Wrote " + file.string();
  message_until_ = ImGui::GetTime() + 6.0;
}

void DeveloperToolsLayer::OnBeginPresent() {
  drawing_ =
      imgui_ && (console_open_ || profiler_mode_ != ProfilerMode::kClosed);
  if (!drawing_) {
    if (imgui_) {
      ImGui::GetIO().SetAppAcceptingEvents(false);
    }
    return;
  }
  ProfileScope zone("Developer tools");
  ImGuiIO& io = ImGui::GetIO();
  io.SetAppAcceptingEvents(console_open_);
  if (!console_open_) {
    io.ClearInputKeys();
    io.ClearInputMouse();
  }
  // Made for a screen of 1080 lines.
  ImGui::GetStyle().FontScaleMain = std::max(
      static_cast<float>(Engine::app().GetWindowSize().height) / 1080.0f,
      1.0f);
  imgui_->OnBeginPresent();
  if (profiler_mode_ != ProfilerMode::kClosed) {
    DrawProfiler();
  }
  if (console_open_) {
    console_.Draw();
  }
}

void DeveloperToolsLayer::DrawProfiler() {
  const ImGuiViewport& screen = *ImGui::GetMainViewport();
  const float font = ImGui::GetFontSize();
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {font * 0.5f, font * 0.2f});
  ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {font * 0.3f, 0.0f});
  ImGui::SetNextWindowPos({font * 0.7f, font * 0.7f}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSizeConstraints(
      {font * 38.0f, 0.0f}, {font * 38.0f, screen.Size.y - font * 1.4f});
  ImGui::SetNextWindowBgAlpha(0.8f);
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                           ImGuiWindowFlags_AlwaysAutoResize |
                           ImGuiWindowFlags_NoFocusOnAppearing;
  if (!console_open_) {
    flags |= ImGuiWindowFlags_NoInputs;
  }
  if (ImGui::Begin("Profiler", nullptr, flags)) {
    profiler_view_.DrawSummary();
    if (profiler_mode_ == ProfilerMode::kZones) {
      profiler_view_.DrawZones();
    }
    if (ImGui::GetTime() < message_until_) {
      ImGui::TextWrapped("%s", message_.c_str());
    } else {
      ImGui::TextDisabled("F6 next view   F10 save to a file");
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void DeveloperToolsLayer::OnPresent() {
  if (!drawing_) {
    return;
  }
  ProfileScope zone("Developer tools");
  GpuTimerScope gpu_zone(Engine::renderer()->gpu_timer(),
                         Engine::renderer()->GetCommandBuffer().handle_);
  imgui_->OnPresent();
}

}  // namespace wiesel
