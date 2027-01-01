
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_application.h"

#include <SDL3/SDL_timer.h>

#include "asset/w_asset_manager.h"
#include "audio/w_audio.h"
#include "cursor/w_cursor.h"
#include "debug/w_profile_scope.h"
#include "events/w_network_events.h"
#include "networking/w_matchmaking_manager.h"
#include "networking/w_network.h"
#include "networking/w_replication_manager.h"
#include "input/w_input.h"
#include "scene/w_scene_manager.h"
#include "script/w_scriptmanager.h"
#include "systems/w_particle_system.h"
#include "util/w_discord_rpc.h"
#include "w_engine.h"

namespace wiesel {

Application::Application(const WindowProperties&& window_props,
                         const RendererProperties&& renderer_props) {

  layer_counter_ = 0;
  is_running_ = true;
  is_minimized_ = false;

  // Headless skips both, which is the whole point: no window to open and no
  // Vulkan device to find. Everything below the renderer still initializes.
  if (Engine::properties().headless) {
    LOG_INFO("Headless mode: no window, no renderer");
    return;
  }

  Engine::InitWindow(std::move(window_props));
  window_ = Engine::window();
  SetMaxFPS(max_fps_);
  window_->SetEventHandler(WIESEL_BIND_FN(Application::OnEvent));

  window_->GetWindowFramebufferSize(window_size_);
  if (window_size_.width == 0 || window_size_.height == 0) {
    is_minimized_ = true;
  }

  Engine::InitRenderer(std::move(renderer_props));
}

Application::~Application() {
  LOG_DEBUG("Destroying Application");

  for (const auto& item : layers_ | std::views::reverse) {
    item->OnDetach();
  }
  layers_.clear();
  // While scripts still have everything they may use when they end.
  if (Engine::renderer()) {
    Engine::renderer()->WaitDeviceIdle();
  }
  Engine::scene_manager().UnloadAll();
}

void Application::OnEvent(Event& event) {
  PROFILE_ZONE_SCOPED_N("Application::OnEvent");

  // Track input activity for idle detection
  if (event.IsInCategory(EventCategory::kEventCategoryInput)) {
    had_input_this_frame_ = true;
  }
  Engine::input().Track(event);

  EventDispatcher dispatcher(event);

  dispatcher.Dispatch<WindowClosedEvent>(WIESEL_BIND_FN(OnWindowClose));
  dispatcher.Dispatch<WindowResizedEvent>(WIESEL_BIND_FN(OnWindowResize));
  dispatcher.Dispatch<WindowMinimizedEvent>(WIESEL_BIND_FN(OnWindowMinimized));
  dispatcher.Dispatch<WindowRestoredEvent>(WIESEL_BIND_FN(OnWindowRestored));
  // Scripts hear of it while they can still use the graphics card.
  const bool is_background =
      event.GetEventType() == BackgroundEvent::GetStaticType();
  const bool entered =
      is_background && static_cast<BackgroundEvent&>(event).entered();
  if (is_background && !entered) {
    LeaveBackground();
  }

  for (auto it = layers_.rbegin(); it != layers_.rend(); ++it) {
    const auto& layer = *it;
    if (event.handled_) {
      break;
    }

    {
      PROFILE_ZONE_SCOPED_N("Layer::OnEvent");
      layer->OnEvent(event);
    }
  }

  if (!event.handled_) {
    PROFILE_ZONE_SCOPED_N("InputManager::OnEvent");
    Engine::input().OnEvent(event);
  }
  if (entered) {
    EnterBackground();
  }
}

void Application::PushLayer(const std::shared_ptr<Layer>& layer) {
  layers_.push_back(layer);
  layer->id_ = layer_counter_++;
  layer->OnAttach();
}

void Application::RemoveLayer(const std::shared_ptr<Layer>& layer) {
  // todo
}

#ifdef SDL_PLATFORM_IOS
void DrawFramesIos(void (*draw)());
void KeepRunningInBackgroundIos(float seconds);
#endif

void Application::SetMaxFPS(float_t max_fps) {
  max_fps_ = max_fps;
  // TOCHECK: whether frames come evenly at 60 and at 120, on a phone.
  screen_limits_fps_ = window_ && window_->SetScreenRate(max_fps);
}

void Application::LimitFrameRate() {
  const float_t own_limit = screen_limits_fps_ ? 0.0f : max_fps_;
  const float_t fps = is_idle_ ? idle_max_fps_ : own_limit;
  if (fps > 0.0f) {
    // From start to start, so the work of a frame counts towards its time.
    const uint64_t next =
        frame_start_ns_ + static_cast<uint64_t>(SDL_NS_PER_SECOND / fps);
    const uint64_t now = SDL_GetTicksNS();
    if (now < next) {
      SDL_DelayPrecise(next - now);
    }
  }
  frame_start_ns_ = SDL_GetTicksNS();
}

// What the profiler counts, at the end of a frame.
static FrameCounts CountFrame(bool headless) {
  static int collections_before = 0;
  FrameCounts counts;
  const int collections = Engine::script_manager().CountGarbageCollections();
  counts.garbage_collections = static_cast<uint32_t>(
      collections - std::exchange(collections_before, collections));
  for (const std::unique_ptr<Scene>& scene :
       Engine::scene_manager().GetLoadedScenes()) {
    if (const auto* particles = scene->GetSystem<ParticleSystem>()) {
      counts.particles += particles->GetParticleCount(*scene);
    }
  }
  if (!headless) {
    const RenderStats& stats = Engine::renderer()->GetStats();
    counts.draw_calls = stats.draw_calls;
    counts.triangles = stats.triangles;
    const LightsUniformData& lights = Engine::renderer()->lights_data();
    counts.lights = lights.direct_light_count + lights.point_light_count;
  }
  return counts;
}

void Application::Run() {
  PROFILE_THREAD("Application Thread");
  previous_frame_ = Time::GetTime();
#ifdef SDL_PLATFORM_IOS
  // The screen asks for every frame. An endless loop would leave the system no
  // time to hand over touches. This returns at once.
  DrawFramesIos([] {
    Application& app = Engine::app();
    if (app.is_running_) {
      app.RunFrame();
      return;
    }
    Logger::CloseFile();
    std::_Exit(app.exit_code_);
  });
#else
  while (is_running_) {
    RunFrame();
  }
  // Cleaning up needs the graphics card.
  background_lock_ = {};
#endif
}

void Application::RunFrame() {
  const EngineProperties& props = Engine::properties();
  const bool headless = props.headless;
  // A fixed delta is what makes a run reproducible; wall-clock timing cannot
  // promise the same sequence of physics steps twice.
  const bool use_fixed_delta = props.fixed_delta > 0.0f;
  const std::shared_ptr<Renderer> renderer =
      headless ? nullptr : Engine::renderer();
  PROFILE_FRAME_MARK();
  Engine::profiler().NextFrame();
  // Before input is polled, so the wait does not add to its latency.
  // Headless runs as fast as it can; there is no display to pace to and a
  // test should not wait on a frame cap.
  if (!headless) {
    ProfileScope zone = ProfileScope::Waiting("Frame limit");
    LimitFrameRate();
  }
  float time = Time::GetTime();
  delta_time_ = time - previous_frame_;
  previous_frame_ = time;
  constexpr float kHitchSeconds = 0.25f;
  if (props.is_test_app && delta_time_ > kHitchSeconds) {
    LOG_INFO("A frame took {:.0f} ms", delta_time_ * 1000.0f);
  }

  if (use_fixed_delta) {
    delta_time_ = props.fixed_delta;
  }

  // Clamp delta to avoid physics/animation explosions after hibernation or debugger pause
  if (delta_time_ > 0.25f && !use_fixed_delta) {
    delta_time_ = 0.25f;
  }

  fps_timer_ += delta_time_;
  frame_count_++;

  if (fps_timer_ >= 1.0f) {
    fps_ = static_cast<float>(frame_count_) / fps_timer_;
    frame_count_ = 0;
    fps_timer_ = 0.0f;
  }

  // Idle detection: uses had_input_this_frame_ set by OnEvent
  bool has_input = had_input_this_frame_;
  had_input_this_frame_ = false;

  if (has_input) {
    idle_timer_ = 0.0f;
    if (is_idle_) {
      is_idle_ = false;
      LOG_DEBUG("Idle mode disabled");
    }
  } else {
    idle_timer_ += delta_time_;
    if (idle_timer_ >= idle_timeout_ && !is_idle_) {
      is_idle_ = true;
      LOG_DEBUG("Idle mode enabled ({}fps)", idle_max_fps_);
    }
  }

  // INPUT ORDERING (fragile - do not reorder):
  // 1. Engine::input().Update() forgets what went down or up last frame
  // 2. window_->OnUpdate() polls OS events, dispatches press/release to InputManager
  // 3. Layer updates read IsMouseButtonDown/Up
  // If Update() runs after OnUpdate(), the single-frame Down/Up signals are lost.
  Engine::input().Update();
  if (!headless) {
    ProfileScope zone("Events");
    window_->OnUpdate();
    if (window_resized_ && !background_lock_) {
      window_->GetWindowFramebufferSize(window_size_);
      renderer->RecreateSwapChain();
      window_resized_ = false;
    }
  }

  {
    ProfileScope zone("Audio");
    Engine::audio().Update(delta_time_);
  }
  {
    ProfileScope zone("Network");
    Engine::network().Update();
    Engine::matchmaking().Update([](const MatchmakingEvent& update) {
      MatchmakingUpdateEvent event(update);
      Engine::BroadcastEvent(event);
    });
    if (!headless) {
      Engine::discord_rpc().Update();
    }
  }
  if (background_lock_) {
    // Nobody plays. Only connections and the events of the system go on.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return;
  }
  if (!headless) {
    // Cursor state is a window concept.
    Engine::cursor_manager().Update(delta_time_);
  }
  {
    ProfileScope zone("Main thread tasks");
    ExecuteQueue();
  }
  Engine::replication_manager().Update(delta_time_);

  float_t scaled_delta = delta_time_ * time_scale_;
  world_time_ += scaled_delta;
  {
    ProfileScope zone("Update");
    for (const auto& layer : layers_) {
      layer->OnUpdate(scaled_delta);
    }
  }
  if (headless) {
    frames_run_++;
    if (props.max_frames > 0 && frames_run_ >= props.max_frames) {
      LOG_INFO("Headless: ran {} frames, stopping", frames_run_);
      is_running_ = false;
    }
  } else if (!is_minimized_) {
    ProfileScope zone("Render");
    renderer->BeginRender();
    for (const auto& layer : layers_) {
      layer->OnPrePresent();
    }
    if (renderer->BeginPresent()) {
      for (const auto& layer : layers_) {
        layer->OnBeginPresent();
      }
      for (const auto& layer : layers_) {
        layer->OnPresent();
      }
      renderer->EndPresent();
    }
    for (const auto& layer : layers_) {
      layer->OnPostPresent();
    }
  }
  for (const auto& layer : layers_) {
    layer->OnFrameEnd();
  }
  if (Engine::profiler().recording()) {
    Engine::profiler().SetCounts(CountFrame(headless));
  }
}

void Application::Close(int exit_code) {
  LOG_INFO("Closing the application!");
  exit_code_ = exit_code;
  is_running_ = false;
}

bool Application::OnWindowClose(WindowClosedEvent& event) {
  Close();
  return true;
}

bool Application::OnWindowResize(WindowResizedEvent& event) {
  window_resized_ = true;
  return false;
}

bool Application::OnWindowMinimized(WindowMinimizedEvent& event) {
  is_minimized_ = true;
  return false;
}

bool Application::OnWindowRestored(WindowRestoredEvent& event) {
  is_minimized_ = false;
  return false;
}

void Application::EnterBackground() {
  if (background_lock_) {
    return;
  }
  LOG_INFO("Entered the background");
#ifdef SDL_PLATFORM_IOS
  // For the last messages of the network, which has a thread of its own.
  KeepRunningInBackgroundIos(2.0f);
#endif
  Engine::audio().SetSuspended(true);
  Engine::renderer()->WaitDeviceIdle();
  background_lock_ = Engine::renderer()->LockQueues();
}

void Application::LeaveBackground() {
  if (!background_lock_) {
    return;
  }
  LOG_INFO("Left the background");
  background_lock_ = {};
  Engine::audio().SetSuspended(false);
}

std::shared_ptr<AppWindow> Application::GetWindow() {
  return window_;
}

const WindowSize& Application::GetWindowSize() {
  return window_size_;
}

void Application::SubmitToMainThread(std::function<void()> fn) {
  std::scoped_lock<std::mutex> lock(main_thread_queue_mutex_);
  main_thread_queue_.emplace_back(fn);
}

void Application::ExecuteQueue() {
  // Taken first and run without the lock, so that a task can submit another.
  std::vector<std::function<void()>> tasks;
  {
    std::scoped_lock<std::mutex> lock(main_thread_queue_mutex_);
    tasks.swap(main_thread_queue_);
  }
  for (const std::function<void()>& task : tasks) {
    task();
  }
}

}  // namespace wiesel