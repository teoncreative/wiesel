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

#include <array>
#include <functional>
#include <unordered_map>

#include "asset/w_asset_handle.h"
#include "rendering/w_shader.h"
#include "w_pch.h"

namespace wiesel {

class Pipeline;
class Renderer;
struct Material;

// The GLSL of a .wshader asset: a surface() function that a material adds to
// the mesh fragment shaders. mesh_surface.glsl documents what it reads and
// writes.
struct SurfaceShader {
  std::string source;
};

// Pastes a surface shader into a mesh fragment shader at its "//@surface"
// line and defines WIESEL_SURFACE from there on. #line directives keep
// compiler messages pointing at the asset's own lines, reported as source
// string 1, and at the template's lines after it. A template without the
// marker comes back unchanged.
std::string SpliceSurfaceShader(const std::string& template_source,
                                const std::string& surface_source);

// The pipelines one mesh pass draws with: the engine's own, and one per
// surface shader in use, each single and double sided. Built on demand and
// rebuilt when a shader asset changes.
class SurfacePipelineSet {
 public:
  // Builds the pass's pipeline around a fragment shader.
  using Builder = std::function<std::shared_ptr<Pipeline>(
      std::shared_ptr<Shader> fragment, bool double_sided)>;

  // `fragment_template` names the pass's fragment shader, which must carry
  // the "//@surface" marker.
  SurfacePipelineSet(std::shared_ptr<Renderer> renderer,
                     ShaderProperties fragment_template, Builder builder);
  ~SurfacePipelineSet();

  // The pipeline to draw `material` with. That is the engine's own when the
  // material has no surface shader, while the shader loads, and when it does
  // not compile, which is logged once per version of the asset.
  Pipeline* Get(const Material* material, bool double_sided);

 private:
  struct Variant {
    bool built = false;
    uint32_t version = 0;
    // Null when the shader did not compile.
    std::shared_ptr<Shader> fragment;
    std::array<std::shared_ptr<Pipeline>, 2> pipelines;
  };

  Pipeline* Stock(bool double_sided);
  void Rebuild(Variant& variant, AssetHandle handle,
               const SurfaceShader& shader, uint32_t version);

  std::shared_ptr<Renderer> renderer_;
  ShaderProperties fragment_template_;
  Builder builder_;
  std::string template_source_;
  std::shared_ptr<Shader> stock_fragment_;
  std::array<std::shared_ptr<Pipeline>, 2> stock_;
  std::unordered_map<AssetHandle, Variant> variants_;
};

}  // namespace wiesel
