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

#include "animation/w_animation_player.h"
#include "w_anim_fields.h"
#include "w_blend_field.h"

// The settings of the parts of an AnimationController, as the controller
// window shows them for what is selected. Each returns whether it changed
// something.
namespace wiesel::editor {

struct AnimPropertiesContext {
  AnimationController& controller;
  const RigNodes& rig;
  // Plays the controller in the open scene, null for none.
  const AnimationPlayer* player = nullptr;
  // Set to the editor id of a transition that should be shown next.
  int32_t show_transition = -1;
};

bool LayerProperties(AnimPropertiesContext& context, size_t index);
// `blend` belongs to the motion of the state.
bool StateProperties(AnimPropertiesContext& context, AnimationLayer& layer,
                     AnimationState& state, BlendFieldState& blend);
bool TransitionProperties(AnimPropertiesContext& context, AnimationLayer& layer,
                          AnimationTransition& transition);
bool ConstraintProperties(AnimPropertiesContext& context,
                          RigConstraint& constraint);

}  // namespace wiesel::editor
