//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "layer/w_layeruidebugger.h"

#include <RmlUi/Debugger.h>

#include "events/w_keyevents.h"
#include "scene/w_scene.h"
#include "scene/w_scene_manager.h"
#include "ui/w_ui_document.h"
#include "w_engine.h"

namespace wiesel {

void UIDebuggerLayer::OnDetach() {
  if (host_ != nullptr) {
    Rml::Debugger::Shutdown();
    host_ = nullptr;
  }
}

void UIDebuggerLayer::OnEvent(Event& event) {
  if (event.GetEventType() != KeyPressedEvent::GetStaticType() ||
      static_cast<KeyPressedEvent&>(event).GetKeyCode() != KeyF8) {
    return;
  }
  for (const std::unique_ptr<Scene>& scene :
       Engine::scene_manager().GetLoadedScenes()) {
    auto documents =
        scene->GetAllEntitiesWith<UIDocumentComponent, UIDocumentRuntime>();
    for (entt::entity entity : documents) {
      Rml::Context* context =
          documents.template get<UIDocumentRuntime>(entity).rml_context;
      if (context != nullptr &&
          documents.template get<UIDocumentComponent>(entity).visible) {
        Toggle(context);
        return;
      }
    }
  }
}

void UIDebuggerLayer::Toggle(Rml::Context* context) {
  if (context == host_) {
    Rml::Debugger::SetVisible(!Rml::Debugger::IsVisible());
    return;
  }
  OnDetach();
  Rml::Debugger::Initialise(context);
  Rml::Debugger::SetVisible(true);
  host_ = context;
}

}  // namespace wiesel
