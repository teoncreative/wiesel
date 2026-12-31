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
#include "w_application.h"
#include "w_engine.h"

namespace wiesel {

void RegisterEngineCommands(DeveloperConsole& console) {
  console.Register(
      "host_timescale", "Set game time scale (e.g. host_timescale 0.5)",
      Params::Make(Params::Float("scale", 1.0f)),
      [&console](const CommandContext& ctx) {
        Application& app = Engine::app();
        if (!ctx.Has("scale")) {
          console.LogInfo("host_timescale = " +
                          std::to_string(app.GetTimeScale()));
          return;
        }
        float scale = ctx.Float("scale");
        app.SetTimeScale(scale);
        console.LogInfo("host_timescale set to " + std::to_string(scale));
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
}

}  // namespace wiesel
