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

#include <SDL3/SDL_time.h>

#include "w_application.h"
#include "w_engine.h"

namespace wiesel {

void RegisterEngineCommands(DeveloperConsole& console) {
  console.Register(
      "ws_timescale", "Set game time scale (e.g. ws_timescale 0.5)",
      Params::Make(Params::Float("scale", 1.0f)),
      [&console](const CommandContext& ctx) {
        Application& app = Engine::app();
        if (!ctx.Has("scale")) {
          console.LogInfo("ws_timescale = " +
                          std::to_string(app.GetTimeScale()));
          return;
        }
        float scale = ctx.Float("scale");
        app.SetTimeScale(scale);
        console.LogInfo("ws_timescale set to " + std::to_string(scale));
      },
      kCommandHostOnly);

  console.Register(
      "max_fps", "Set max FPS limit (0 = unlimited)",
      Params::Make(Params::Float("fps", 0.0f)),
      [&console](const CommandContext& ctx) {
        Application& app = Engine::app();
        if (!ctx.Has("fps")) {
          console.LogInfo("max_fps = " + std::to_string(app.GetMaxFPS()));
          return;
        }
        float fps = ctx.Float("fps");
        app.SetMaxFPS(fps);
        console.LogInfo("max_fps set to " + std::to_string(fps));
      });

  console.Register(
      "safe_insets",
      "Pretend that so many pixels at the sides are covered, as by a notch",
      Params::Make(Params::Vec4("left top right bottom")),
      [](const CommandContext& ctx) {
        const glm::vec4 insets = ctx.Vec4("left top right bottom");
        Engine::window()->SetTestInsets(
            Insets{insets.x, insets.y, insets.z, insets.w});
      });

  console.Register(
      "screenshot", "Save the screen in the folder of the game's saves",
      Params::Make(Params::Int("frames later", 0)),
      [&console](const CommandContext& ctx) {
        const std::optional<std::filesystem::path> folder =
            Engine::vfs()->MakeUserFolder("user://screenshots");
        if (!Engine::renderer() || !folder) {
          console.LogError("There is no picture or no place to save it");
          return;
        }
        SDL_Time now = 0;
        SDL_DateTime time{};
        SDL_GetCurrentTime(&now);
        SDL_TimeToDateTime(now, &time, true);
        Engine::renderer()->SaveScreenshot(
            *folder / std::format("{}-{:02}-{:02} {:02}-{:02}-{:02}.png",
                                  time.year, time.month, time.day, time.hour,
                                  time.minute, time.second),
            static_cast<uint32_t>(std::max(ctx.Int("frames later", 0), 0)));
      });

  console.Register(
      "gpu_memory", "Write what the graphics memory holds to user://",
      [&console](const CommandContext&) {
        if (!Engine::renderer()) {
          console.LogError("There is no graphics memory in use");
          return;
        }
        Engine::vfs()->WriteUserFile("user://gpu_memory.json",
                                     Engine::renderer()->DescribeMemory());
        console.LogInfo("Wrote user://gpu_memory.json");
      });

  console.Register(
      "mobile", "Pretend that the game runs on a phone",
      Params::Make(Params::Bool("on", true)), [](const CommandContext& ctx) {
        Engine::app().SetMobile(ctx.Bool("on", true));
      });
}

}  // namespace wiesel
