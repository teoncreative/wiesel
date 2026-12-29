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

#include "layer/w_layer.h"

namespace Rml {
class Context;
}

namespace wiesel {

// F8 opens the debugger of RmlUi on the first visible UI document. Exported
// games do not have it.
class UIDebuggerLayer : public Layer {
 public:
  UIDebuggerLayer() : Layer("UI Debugger Layer") {}

  void OnDetach() override;
  void OnEvent(Event& event) override;

 private:
  void Toggle(Rml::Context* context);

  // The one the debugger is in. Null until it was opened once.
  Rml::Context* host_ = nullptr;
};

}  // namespace wiesel
