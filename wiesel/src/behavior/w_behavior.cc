
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "behavior/w_behavior.h"
#include <filesystem>

namespace wiesel {

void IBehavior::OnUpdate(float_t delta_time) {}

void IBehavior::OnEvent(Event& event) {}

void IBehavior::SetEnabled(bool enabled) {
  enabled_ = enabled;
}

void BehaviorsComponent::OnEvent(Event& event) {
  for (const auto& entry : behaviors_) {
    entry.second->OnEvent(event);
  }
}

void IBehavior::End() {
  if (HasStarted() && !std::exchange(ended_, true)) {
    OnDestroy();
  }
}

void BehaviorsComponent::End() {
  // They may add others to their entity on the way.
  std::vector<IBehavior*> behaviors;
  for (const auto& [name, behavior] : behaviors_) {
    behaviors.push_back(behavior.get());
  }
  for (IBehavior* behavior : behaviors) {
    behavior->End();
  }
}

}  // namespace wiesel