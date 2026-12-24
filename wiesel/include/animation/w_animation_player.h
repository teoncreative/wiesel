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

#include "animation/w_animation_controller.h"
#include "animation/w_pose.h"
#include "animation/w_rig_constraints.h"
#include "w_pch.h"

namespace wiesel {

// Plays an AnimationController: runs the state machine of every layer and
// lays the motions over each other. Needs no renderer and no engine.
class AnimationPlayer {
 public:
  using ClipPtr = std::shared_ptr<const AnimClipAssetData>;
  // Hands out a loaded clip, or null for one that cannot be.
  using ClipSource = std::function<ClipPtr(AssetHandle)>;

  // A clip that plays at the moment. Time is in its ticks.
  struct Playing {
    ClipPtr clip;
    float time = 0.0f;
    float weight = 0.0f;
    // It does not loop, and has shown its last frame before.
    bool over = false;
  };

  AnimParams parameters;

  // Does nothing for the one it has, or for null, which is what an asset is
  // while it is loaded again. On another one, parameters keep what was set
  // for them and layers the state they are in, as far as it exists.
  void SetController(std::shared_ptr<const AnimationController> controller);

  const AnimationController* controller() const { return controller_.get(); }

  void SetBool(const std::string& name, bool value);
  void SetInt(const std::string& name, int value);
  void SetFloat(const std::string& name, float value);
  void SetTrigger(const std::string& name);
  bool GetBool(const std::string& name) const;
  int GetInt(const std::string& name) const;
  float GetFloat(const std::string& name) const;
  // A parameter as weights and blends see it, on its way to a new value.
  // `fallback` stands in for one that does not exist or has no name.
  float Number(const std::string& name, float fallback) const;

  // Goes to a state within `blend` seconds. Without a layer it is the first
  // that has a state of this name. Before there is a controller it is kept
  // for the one to come.
  void Play(const std::string& state, float blend = 0.0f,
            const std::string& layer = "");
  // The name of the state a layer is in, empty for none.
  std::string CurrentState(size_t layer = 0) const;
  // How many times the state of a layer has played its motion.
  float StateTime(size_t layer = 0) const;
  // From 0 to 1 while a layer goes over to another state, 1 otherwise.
  float TransitionProgress(size_t layer = 0) const;
  // The clips the state of a layer is made of right now.
  std::vector<Playing> PlayingClips(size_t layer = 0) const;

  // The weight of a layer in the final pose, from 0 to 1.
  float LayerWeight(size_t layer) const;

  // Takes the transitions that are due and moves every layer on.
  void Advance(float delta_time, const ClipSource& clips);

  // The pose of a model at the moment, without the constraints. `pose` comes
  // in at rest, which is what no layer moves.
  void Evaluate(const std::shared_ptr<const Model>& model, LocalPose& pose);

 private:
  struct LayerRuntime {
    int32_t state = -1;
    // Rounds of the motion played, and the place in the current one.
    float rounds = 0.0f;
    float phase = 0.0f;
    // Nothing in the state takes any time, such as a pose.
    bool still = false;
    bool over = false;
    // Entered at the start and not moved yet.
    bool fresh = true;
    // For each point of the motion.
    std::vector<float> weights;
    std::vector<float> own_phases;
    std::vector<ClipPtr> clips;

    // Seconds to go over to a state that was just entered, negative for none.
    float pending_blend = -1.0f;
    PoseTransition transition;
    // The last two poses this layer made.
    LocalPose shown;
    LocalPose before;
    float shown_time = 0.0f;

    std::vector<float> mask;
  };

  struct Request {
    std::string state;
    float blend;
    std::string layer;
  };

  void FadeParameters(float delta_time);
  void Enter(size_t layer, int32_t state, float blend, bool keep_time);
  // Whether one was due.
  bool TakeTransition(size_t layer, std::set<std::string>& used);
  void AdvanceMotion(size_t layer, float delta_time, const ClipSource& clips);
  void BindModel(const std::shared_ptr<const Model>& model,
                 const LocalPose& rest);
  // The state of a layer as a pose, over `under` where no clip moves a node.
  LocalPose SampleLayer(size_t layer, const LocalPose& under, bool first_frame);

  std::shared_ptr<const AnimationController> controller_;
  std::vector<LayerRuntime> layers_;
  std::vector<Request> requests_;
  // Where the parameters with a fade are.
  std::map<std::string, float> fading_;
  float delta_time_ = 0.0f;

  // Bound to the model that was posed last.
  std::weak_ptr<const Model> model_;
  bool masks_bound_ = false;
  LocalPose rest_;
  std::unordered_map<const AnimClipAssetData*, ClipBinding> bindings_;
};

bool EvaluateCondition(const TransitionCondition& condition,
                       const AnimParams& parameters);

}  // namespace wiesel
