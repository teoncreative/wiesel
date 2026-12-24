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

#include <string>
#include <unordered_set>
#include <vector>

#include "animation/w_animation_controller.h"

namespace wiesel {
struct Model;
}

// Fields for what an AnimationController names: its parameters, and the bones
// of a model it does not know. Each returns true when it changed its value.
namespace wiesel::editor {

using AnimParameters = std::map<std::string, AnimParam>;

// The nodes of the model the bones are picked from. Without one every name
// is fine.
struct RigNodes {
  struct Node {
    std::string name;
    int depth = 0;
    bool is_bone = false;
  };

  std::vector<Node> nodes;
  std::unordered_set<std::string> names;

  bool IsMissing(const std::string& name) const;
  static RigNodes From(const Model& model);
};

const char* ParameterTypeName(AnimParamType type);
const char* ParameterTypeIcon(AnimParamType type);

// Ends a ui::section with some room below its last item.
void EndPaddedSection();
// A tooltip for the last item.
void FieldHint(const char* text);
// An orange line with a sign in front.
void Warning(const std::string& text);

using NameCheck = std::function<bool(const std::string&)>;

// A name that is taken over when the field is left, because other things
// refer to it. Nothing when it is empty or `is_taken` refuses it.
std::optional<std::string> NameInput(const char* id, const std::string& name,
                                     const NameCheck& is_taken);
// The same behind a label.
std::optional<std::string> NameField(const char* label, const std::string& name,
                                     const NameCheck& is_taken);

// Picks one of the parameters, or none. A name that is not there any more
// stays, in orange.
bool ParameterField(const char* label, std::string& name,
                    const AnimParameters& parameters,
                    const char* none_label = "(None)");

// A bone by name, typed or picked from the rig.
bool BoneField(const char* label, std::string& bone, const RigNodes& rig,
               const char* none_label = "");

// A list of bones. BoneWeight also has its weight in the row, dragged between
// `min` and `max`.
bool BoneListField(const char* id, std::vector<BoneWeight>& bones,
                   const RigNodes& rig, float min, float max);
bool BoneListField(const char* id, std::vector<std::string>& bones,
                   const RigNodes& rig);

}  // namespace wiesel::editor
