//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_animation_player.h"

#include "animation/w_animation_clip_asset.h"
#include "rendering/w_mesh.h"

namespace wiesel {

bool EvaluateCondition(const TransitionCondition& cond,
                       const std::map<std::string, AnimParam>& params) {
  auto it = params.find(cond.param_name);
  if (it == params.end()) {
    return false;
  }

  const auto& param = it->second;

  switch (cond.param_type) {
    case AnimParamType::Trigger:
      return param.b;

    case AnimParamType::Bool:
      switch (cond.op) {
        case ConditionOp::Equals:
          return param.b == cond.value.b;
        case ConditionOp::NotEquals:
          return param.b != cond.value.b;
        default:
          return false;
      }

    case AnimParamType::Int:
      switch (cond.op) {
        case ConditionOp::Equals:
          return param.i == cond.value.i;
        case ConditionOp::NotEquals:
          return param.i != cond.value.i;
        case ConditionOp::Greater:
          return param.i > cond.value.i;
        case ConditionOp::Less:
          return param.i < cond.value.i;
      }
      break;

    case AnimParamType::Float:
      switch (cond.op) {
        case ConditionOp::Equals:
          return std::abs(param.f - cond.value.f) <= 0.001f;
        case ConditionOp::NotEquals:
          return std::abs(param.f - cond.value.f) > 0.001f;
        case ConditionOp::Greater:
          return param.f > cond.value.f;
        case ConditionOp::Less:
          return param.f < cond.value.f;
      }
      break;
  }
  return false;
}

// --- Controller ---

int32_t AnimationLayer::FindState(const std::string& state_name) const {
  for (size_t i = 0; i < states.size(); i++) {
    if (states[i].name == state_name) {
      return static_cast<int32_t>(i);
    }
  }
  return -1;
}

int32_t AnimationController::FindLayer(const std::string& name) const {
  for (size_t i = 0; i < layers.size(); i++) {
    if (layers[i].name == name) {
      return static_cast<int32_t>(i);
    }
  }
  return -1;
}

namespace {

std::vector<float> LineWeights(const std::vector<MotionPoint>& points,
                               float at) {
  std::vector<float> weights(points.size(), 0.0f);
  // The nearest points on both sides.
  int32_t below = -1;
  int32_t above = -1;
  for (size_t i = 0; i < points.size(); i++) {
    float x = points[i].at.x;
    if (x <= at && (below < 0 || x > points[below].at.x)) {
      below = static_cast<int32_t>(i);
    }
    if (x >= at && (above < 0 || x < points[above].at.x)) {
      above = static_cast<int32_t>(i);
    }
  }
  if (below < 0 || above < 0 || points[below].at.x == points[above].at.x) {
    // Neither is there for a parameter that is no number.
    weights[std::max({below, above, 0})] = 1.0f;
    return weights;
  }
  float t =
      (at - points[below].at.x) / (points[above].at.x - points[below].at.x);
  weights[below] = 1.0f - t;
  weights[above] = t;
  return weights;
}

// The angle from one direction to another, 0 when either has none.
float AngleBetween(const glm::vec2& a, const glm::vec2& b) {
  if (glm::length(a) < 1e-4f || glm::length(b) < 1e-4f) {
    return 0.0f;
  }
  return std::atan2(a.x * b.y - a.y * b.x, glm::dot(a, b));
}

}  // namespace

// In a plane every point holds its ground against each other one, after Rune
// Skovbo Johansen's gradient bands. Around a center they are compared by
// speed and direction instead of along a straight line.
std::vector<float> BlendWeights(const Motion& motion, glm::vec2 at) {
  const std::vector<MotionPoint>& points = motion.points;
  if (points.empty()) {
    return {};
  }
  if (motion.kind == MotionKind::Clip || points.size() == 1) {
    std::vector<float> weights(points.size(), 0.0f);
    weights[0] = 1.0f;
    return weights;
  }
  if (motion.kind == MotionKind::Line) {
    return LineWeights(points, at.x);
  }

  // How much a difference in direction counts next to one in speed.
  constexpr float kDirection = 2.0f;
  std::vector<float> weights(points.size(), 1.0f);
  float sum = 0.0f;
  for (size_t i = 0; i < points.size(); i++) {
    const glm::vec2& own = points[i].at;
    for (size_t j = 0; j < points.size(); j++) {
      const glm::vec2& other = points[j].at;
      if (i == j || own == other) {
        continue;
      }
      glm::vec2 to_other = other - own;
      glm::vec2 to_input = at - own;
      if (motion.kind == MotionKind::Directions) {
        float speed =
            std::max(0.5f * (glm::length(own) + glm::length(other)), 1e-4f);
        float turn = AngleBetween(own, other);
        float input = AngleBetween(own, at);
        if (input * turn < 0.0f) {
          // On the far side the way around to the other point is longer. It
          // is measured so that both ways agree on the point itself.
          float around = std::abs(turn);
          input = -input * around / (glm::two_pi<float>() - around);
        }
        to_other = {(glm::length(other) - glm::length(own)) / speed,
                    turn * kDirection};
        to_input = {(glm::length(at) - glm::length(own)) / speed,
                    input * kDirection};
      }
      float length = glm::dot(to_other, to_other);
      weights[i] = std::min(
          weights[i],
          length < 1e-8f ? 1.0f : 1.0f - glm::dot(to_input, to_other) / length);
    }
    weights[i] = std::max(weights[i], 0.0f);
    sum += weights[i];
  }
  for (float& weight : weights) {
    weight =
        sum > 0.0f ? weight / sum : 1.0f / static_cast<float>(points.size());
  }
  return weights;
}

// --- Parameters ---

void AnimationPlayer::SetBool(const std::string& name, bool value) {
  parameters[name] = AnimParam::MakeBool(value);
}

void AnimationPlayer::SetInt(const std::string& name, int value) {
  parameters[name] = AnimParam::MakeInt(value);
}

void AnimationPlayer::SetFloat(const std::string& name, float value) {
  // One division by zero in a script would stay in every pose from then on.
  if (!std::isfinite(value)) {
    return;
  }
  parameters[name] = AnimParam::MakeFloat(value);
}

void AnimationPlayer::SetTrigger(const std::string& name) {
  AnimParam& parameter = parameters[name];
  parameter.type = AnimParamType::Trigger;
  parameter.b = true;
}

bool AnimationPlayer::GetBool(const std::string& name) const {
  return NumberOf(parameters, name, 0.0f) != 0.0f;
}

int AnimationPlayer::GetInt(const std::string& name) const {
  return static_cast<int>(NumberOf(parameters, name, 0.0f));
}

float AnimationPlayer::GetFloat(const std::string& name) const {
  return NumberOf(parameters, name, 0.0f);
}

float AnimationPlayer::Number(const std::string& name, float fallback) const {
  auto it = fading_.find(name);
  return it != fading_.end() ? it->second
                             : NumberOf(parameters, name, fallback);
}

void AnimationPlayer::FadeParameters(float delta_time) {
  for (const auto& [name, parameter] : controller_->parameters) {
    if (parameter.fade <= 0.0f) {
      continue;
    }
    float goal = NumberOf(parameters, name, 0.0f);
    auto [it, added] = fading_.try_emplace(name, goal);
    if (!added) {
      it->second = glm::mix(goal, it->second,
                            std::exp(-3.0f * delta_time / parameter.fade));
      if (std::abs(it->second - goal) < 1e-3f) {
        it->second = goal;
      }
    }
  }
}

// --- State machines ---

void AnimationPlayer::SetController(
    std::shared_ptr<const AnimationController> controller) {
  if (!controller || controller == controller_) {
    return;
  }
  std::shared_ptr<const AnimationController> before = std::move(controller_);
  std::map<std::string, std::pair<LayerRuntime, std::string>> old;
  if (before) {
    for (size_t i = 0; i < layers_.size(); i++) {
      LayerRuntime& runtime = layers_[i];
      const AnimationLayer& layer = before->layers[i];
      std::string state =
          runtime.state < 0 ? "" : layer.states[runtime.state].name;
      old[layer.name] = {std::move(runtime), state};
    }
  }
  controller_ = std::move(controller);
  masks_bound_ = false;

  for (const auto& [name, parameter] : controller_->parameters) {
    auto [it, added] = parameters.emplace(name, parameter);
    if (added) {
      continue;
    }
    bool untouched = false;
    if (before) {
      auto was = before->parameters.find(name);
      untouched = was != before->parameters.end() &&
                  NumberOf(before->parameters, name, 0.0f) ==
                      NumberOf(parameters, name, 0.0f);
    }
    if (untouched || it->second.type != parameter.type) {
      it->second = parameter;
    }
  }
  std::erase_if(fading_, [this](const auto& entry) {
    auto it = controller_->parameters.find(entry.first);
    return it == controller_->parameters.end() || it->second.fade <= 0.0f;
  });

  layers_.clear();
  layers_.resize(controller_->layers.size());
  for (size_t i = 0; i < layers_.size(); i++) {
    const AnimationLayer& layer = controller_->layers[i];
    auto it = old.find(layer.name);
    int32_t state = it == old.end() ? -1 : layer.FindState(it->second.second);
    if (state >= 0) {
      layers_[i] = std::move(it->second.first);
      layers_[i].state = state;
      layers_[i].weights.clear();
      layers_[i].clips.clear();
      layers_[i].own_phases.resize(layer.states[state].motion.points.size());
    } else {
      Enter(i, layer.FindState(layer.default_state), 0.0f, false);
    }
  }
  std::vector<Request> requests = std::move(requests_);
  requests_.clear();
  for (const Request& request : requests) {
    Play(request.state, request.blend, request.layer);
  }
}

void AnimationPlayer::Enter(size_t layer, int32_t state, float blend,
                            bool keep_time) {
  LayerRuntime& runtime = layers_[layer];
  runtime.state = state;
  runtime.rounds = 0.0f;
  runtime.still = false;
  runtime.over = false;
  runtime.fresh = !keep_time;
  if (!keep_time) {
    runtime.phase = 0.0f;
    runtime.own_phases.clear();
  }
  runtime.own_phases.resize(
      state < 0
          ? 0
          : controller_->layers[layer].states[state].motion.points.size());
  runtime.weights.clear();
  runtime.clips.clear();
  runtime.pending_blend = blend;
}

void AnimationPlayer::Play(const std::string& state, float blend,
                           const std::string& layer) {
  if (!controller_) {
    requests_.push_back({state, blend, layer});
    return;
  }
  for (size_t i = 0; i < layers_.size(); i++) {
    if (!layer.empty() && controller_->layers[i].name != layer) {
      continue;
    }
    int32_t index = controller_->layers[i].FindState(state);
    if (index >= 0) {
      Enter(i, index, blend, false);
      return;
    }
  }
  LOG_WARN("The animation controller has no state {}", state);
}

std::string AnimationPlayer::CurrentState(size_t layer) const {
  if (!controller_) {
    return requests_.empty() ? "" : requests_.back().state;
  }
  if (layer >= layers_.size() || layers_[layer].state < 0) {
    return "";
  }
  return controller_->layers[layer].states[layers_[layer].state].name;
}

float AnimationPlayer::StateTime(size_t layer) const {
  return layer < layers_.size() ? layers_[layer].rounds : 0.0f;
}

float AnimationPlayer::TransitionProgress(size_t layer) const {
  return layer < layers_.size() ? layers_[layer].transition.Progress() : 1.0f;
}

std::vector<AnimationPlayer::Playing> AnimationPlayer::PlayingClips(
    size_t layer) const {
  std::vector<Playing> out;
  if (layer >= layers_.size() || layers_[layer].state < 0) {
    return out;
  }
  const LayerRuntime& runtime = layers_[layer];
  const Motion& motion =
      controller_->layers[layer].states[runtime.state].motion;
  for (size_t i = 0; i < runtime.clips.size(); i++) {
    if (runtime.clips[i] && runtime.weights[i] > 0.0f) {
      float phase =
          motion.points[i].own_time ? runtime.own_phases[i] : runtime.phase;
      out.push_back({runtime.clips[i], phase * runtime.clips[i]->duration,
                     runtime.weights[i], runtime.over});
    }
  }
  return out;
}

float AnimationPlayer::LayerWeight(size_t layer) const {
  if (layer >= layers_.size()) {
    return 0.0f;
  }
  const AnimationLayer& data = controller_->layers[layer];
  return glm::clamp(data.weight * Number(data.weight_parameter, 1.0f), 0.0f,
                    1.0f);
}

bool AnimationPlayer::TakeTransition(size_t layer,
                                     std::set<std::string>& used) {
  const AnimationLayer& data = controller_->layers[layer];
  const LayerRuntime& runtime = layers_[layer];
  std::string current = CurrentState(layer);
  for (const AnimationTransition& transition : data.transitions) {
    if (!transition.from_state.empty() && transition.from_state != current) {
      continue;
    }
    int32_t to = data.FindState(transition.to_state);
    if (to < 0 || (transition.exit_time >= 0.0f && !runtime.still &&
                   runtime.rounds < transition.exit_time)) {
      continue;
    }
    std::vector<std::string> triggers;
    bool all_met = true;
    for (const TransitionCondition& condition : transition.conditions) {
      all_met = all_met && EvaluateCondition(condition, parameters);
      if (condition.param_type == AnimParamType::Trigger) {
        triggers.push_back(condition.param_name);
      }
    }
    if (!all_met || (to == runtime.state && triggers.empty())) {
      continue;
    }
    used.insert(triggers.begin(), triggers.end());
    Enter(layer, to, transition.blend_duration, transition.keep_time);
    return true;
  }
  return false;
}

void AnimationPlayer::Advance(float delta_time, const ClipSource& clips) {
  // Transitions and fades go forward even while motions play backward.
  delta_time_ = std::abs(delta_time);
  if (!controller_) {
    return;
  }
  FadeParameters(delta_time_);
  // A trigger is there for every layer, and gone after this.
  std::set<std::string> used;
  for (size_t i = 0; i < layers_.size(); i++) {
    bool entered = TakeTransition(i, used);
    AdvanceMotion(i, delta_time, clips);
    // One that waited for the end is taken as soon as that is reached, or a
    // motion that loops would show its first frame again.
    if (!entered && TakeTransition(i, used)) {
      AdvanceMotion(i, 0.0f, clips);
    }
  }
  for (const std::string& trigger : used) {
    parameters[trigger].b = false;
  }
}

void AnimationPlayer::AdvanceMotion(size_t layer, float delta_time,
                                    const ClipSource& clips) {
  LayerRuntime& runtime = layers_[layer];
  if (runtime.state < 0) {
    runtime.still = true;
    return;
  }
  const AnimationState& state =
      controller_->layers[layer].states[runtime.state];
  const Motion& motion = state.motion;
  runtime.weights = BlendWeights(motion, {Number(motion.parameter_x, 0.0f),
                                          Number(motion.parameter_y, 0.0f)});
  runtime.clips.assign(motion.points.size(), nullptr);

  float own_step = delta_time * state.speed;
  float step = own_step * Number(state.speed_parameter, 1.0f);
  // Rounds per second of what plays together, and whether that starts over.
  float rate = 0.0f;
  float together = 0.0f;
  float heaviest = 0.0f;
  bool loops = true;
  bool only_own_time = true;
  bool still = true;
  float own_rate = 0.0f;
  for (size_t i = 0; i < motion.points.size(); i++) {
    const MotionPoint& point = motion.points[i];
    // One that waits for its weight keeps its place, but still moves on.
    if (runtime.weights[i] <= 0.0f && !point.own_time) {
      continue;
    }
    ClipPtr clip = clips(point.clip);
    runtime.clips[i] = clip;
    if (!clip || clip->duration <= 0.0f || clip->ticks_per_second <= 0.0f) {
      continue;
    }
    still = false;
    float pace = point.speed * clip->ticks_per_second / clip->duration;
    if (point.own_time) {
      float& phase = runtime.own_phases[i];
      phase += pace * own_step;
      phase = clip->loop ? phase - std::floor(phase)
                         : glm::clamp(phase, 0.0f, 1.0f);
      own_rate += runtime.weights[i] * pace;
      continue;
    }
    only_own_time = false;
    rate += runtime.weights[i] * pace;
    together += runtime.weights[i];
    if (runtime.weights[i] > heaviest) {
      heaviest = runtime.weights[i];
      loops = clip->loop;
    }
  }
  float moved = 0.0f;
  if (only_own_time) {
    moved = own_step * own_rate;
  } else if (together > 0.0f) {
    moved = step * rate / together;
  }
  if (runtime.fresh && moved != 0.0f) {
    // Played backward, a motion that does not loop begins at its end.
    runtime.phase = moved < 0.0f && !loops ? 1.0f : 0.0f;
    runtime.fresh = false;
  }
  runtime.still = still;
  runtime.over = !loops && ((moved > 0.0f && runtime.phase >= 1.0f) ||
                            (moved < 0.0f && runtime.phase <= 0.0f));
  runtime.rounds += std::abs(moved);
  runtime.phase += moved;
  runtime.phase = loops ? runtime.phase - std::floor(runtime.phase)
                        : glm::clamp(runtime.phase, 0.0f, 1.0f);
}

// --- Poses ---

void AnimationPlayer::BindModel(const std::shared_ptr<const Model>& model,
                                const LocalPose& rest) {
  if (model_.lock() != model || rest_.size() != rest.size()) {
    model_ = model;
    rest_ = rest;
    bindings_.clear();
    masks_bound_ = false;
    for (LayerRuntime& runtime : layers_) {
      runtime.transition.Stop();
      runtime.shown.clear();
      runtime.before.clear();
    }
  }
  if (masks_bound_) {
    return;
  }
  masks_bound_ = true;
  const NodeHierarchy& hierarchy = model->node_hierarchy;
  for (size_t i = 0; i < layers_.size(); i++) {
    const std::vector<BoneWeight>& mask = controller_->layers[i].mask;
    std::vector<float>& weights = layers_[i].mask;
    weights.assign(rest.size(), mask.empty() ? 1.0f : 0.0f);
    std::map<int32_t, float> entries;
    for (const BoneWeight& bone : mask) {
      entries[hierarchy.FindNode(bone.bone)] = bone.weight;
    }
    entries.erase(-1);
    for (size_t node = 0; node < rest.size() && !entries.empty(); node++) {
      int32_t parent = hierarchy.nodes[node].parent_index;
      auto entry = entries.find(static_cast<int32_t>(node));
      if (entry != entries.end()) {
        weights[node] = entry->second;
      } else if (parent >= 0 && static_cast<size_t>(parent) < node) {
        weights[node] = weights[parent];
      }
    }
  }
}

LocalPose AnimationPlayer::SampleLayer(size_t layer, const LocalPose& under,
                                       bool first_frame) {
  LocalPose out = under;
  float sum = 0.0f;
  const std::shared_ptr<const Model> model = model_.lock();
  for (const Playing& playing : PlayingClips(layer)) {
    auto it = bindings_.find(playing.clip.get());
    if (it == bindings_.end()) {
      it = bindings_
               .emplace(playing.clip.get(),
                        BindClip(playing.clip, model->node_hierarchy))
               .first;
    }
    LocalPose sample = under;
    SampleClip(it->second, first_frame ? 0.0f : playing.time, sample);
    sum += playing.weight;
    float share = playing.weight / sum;
    for (size_t i = 0; i < out.size(); i++) {
      out[i] = share >= 1.0f ? sample[i] : Mix(out[i], sample[i], share);
    }
  }
  return out;
}

void AnimationPlayer::Evaluate(const std::shared_ptr<const Model>& model,
                               LocalPose& pose) {
  PROFILE_ZONE_SCOPED_N("AnimationPlayer::Evaluate");
  if (!controller_) {
    return;
  }
  BindModel(model, pose);
  std::vector<float> weights(pose.size());
  for (size_t i = 0; i < layers_.size(); i++) {
    const AnimationLayer& layer = controller_->layers[i];
    LayerRuntime& runtime = layers_[i];
    float weight = LayerWeight(i);
    if (weight <= 0.0f) {
      runtime.transition.Stop();
      runtime.shown.clear();
      runtime.pending_blend = -1.0f;
      continue;
    }
    bool adds = layer.mode == LayerMode::Additive;
    LocalPose motion = SampleLayer(i, adds ? rest_ : pose, false);
    if (adds) {
      motion = PoseDifference(SampleLayer(i, rest_, true), motion);
    }

    if (runtime.pending_blend >= 0.0f) {
      if (runtime.pending_blend > 0.0f && !runtime.shown.empty()) {
        runtime.transition.Start(
            runtime.shown,
            runtime.before.empty() ? runtime.shown : runtime.before,
            runtime.shown_time, motion, runtime.pending_blend);
      } else {
        runtime.transition.Stop();
      }
      runtime.pending_blend = -1.0f;
    }
    runtime.transition.Apply(motion, delta_time_);
    if (delta_time_ > 0.0f) {
      runtime.before = std::move(runtime.shown);
      runtime.shown_time = delta_time_;
    }
    runtime.shown = motion;

    for (size_t node = 0; node < weights.size(); node++) {
      weights[node] = weight * runtime.mask[node];
    }
    if (adds) {
      AddPose(pose, motion, weights);
    } else if (layer.model_space) {
      BlendPoseInModelSpace(model->node_hierarchy, pose, motion, weights);
    } else {
      BlendPose(pose, motion, weights);
    }
  }
}

}  // namespace wiesel
