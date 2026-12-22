//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
#include "rendering/w_surface_shader.h"

#include "asset/w_asset_manager.h"
#include "rendering/w_deletion_queue.h"
#include "rendering/w_material.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "util/w_command.h"
#include "w_engine.h"

namespace wiesel {

namespace {

constexpr std::string_view kSurfaceMarker = "//@surface";

}  // namespace

std::string SpliceSurfaceShader(const std::string& template_source,
                                const std::string& surface_source) {
  // The marker has to start a line.
  size_t marker = template_source.find(kSurfaceMarker);
  while (marker != std::string::npos && marker != 0 &&
         template_source[marker - 1] != '\n') {
    marker = template_source.find(kSurfaceMarker, marker + 1);
  }
  if (marker == std::string::npos) {
    return template_source;
  }
  size_t line_end = template_source.find('\n', marker);
  if (line_end == std::string::npos) {
    line_end = template_source.size();
  }
  // 1-based number of the template line after the marker.
  size_t next_line =
      std::count(template_source.begin(),
                 template_source.begin() + static_cast<std::ptrdiff_t>(marker),
                 '\n') +
      2;

  std::string result = template_source.substr(0, marker);
  result += "#define WIESEL_SURFACE 1\n#line 1 1\n";
  result += surface_source;
  if (surface_source.empty() || surface_source.back() != '\n') {
    result += '\n';
  }
  result += "#line " + std::to_string(next_line) + " 0";
  result += template_source.substr(line_end);
  return result;
}

// TOCHECK: the splice and both compile outcomes are covered by tests, but no
// pipeline built here has drawn on a GPU yet. That includes the phase loops
// in the geometry and transparency features that bind them.

SurfacePipelineSet::SurfacePipelineSet(std::shared_ptr<Renderer> renderer,
                                       ShaderProperties fragment_template,
                                       Builder builder)
    : renderer_(std::move(renderer)),
      fragment_template_(std::move(fragment_template)),
      builder_(std::move(builder)) {
  std::vector<char> text = ReadVirtualFile(fragment_template_.virtual_path);
  template_source_.assign(text.begin(), text.end());
  stock_fragment_ = renderer_->CreateShader(fragment_template_);
}

SurfacePipelineSet::~SurfacePipelineSet() = default;

Pipeline* SurfacePipelineSet::Stock(bool double_sided) {
  std::shared_ptr<Pipeline>& pipeline = stock_[double_sided ? 1 : 0];
  if (!pipeline) {
    pipeline = builder_(stock_fragment_, double_sided);
  }
  return pipeline.get();
}

Pipeline* SurfacePipelineSet::Get(const Material* material, bool double_sided) {
  if (!material || !material->surface_shader.IsValid()) {
    return Stock(double_sided);
  }
  AssetHandle handle = material->surface_shader;
  AssetManager& assets = Engine::asset_manager();
  std::shared_ptr<SurfaceShader> shader =
      assets.GetOrStartLoad<SurfaceShader>(handle);
  if (!shader) {
    return Stock(double_sided);
  }

  Variant& variant = variants_[handle];
  uint32_t version = assets.GetVersion(handle);
  if (!variant.built || variant.version != version) {
    Rebuild(variant, handle, *shader, version);
  }
  if (!variant.fragment) {
    return Stock(double_sided);
  }
  std::shared_ptr<Pipeline>& pipeline = variant.pipelines[double_sided ? 1 : 0];
  if (!pipeline) {
    pipeline = builder_(variant.fragment, double_sided);
  }
  return pipeline.get();
}

void SurfacePipelineSet::Rebuild(Variant& variant, AssetHandle handle,
                                 const SurfaceShader& shader,
                                 uint32_t version) {
  // Frames in flight may still draw with the old pipelines.
  renderer_->GetDeletionQueue().Push(
      [old_pipelines = std::move(variant.pipelines),
       old_fragment = std::move(variant.fragment)]() {});
  variant = {};
  variant.built = true;
  variant.version = version;

  ShaderProperties properties = fragment_template_;
  properties.source_text = SpliceSurfaceShader(template_source_, shader.source);
  std::string log;
  variant.fragment = renderer_->TryCreateShader(std::move(properties), &log);
  if (!variant.fragment) {
    const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
    // Lines reported as "1:N" are line N of the asset.
    DCON_LOG_ERROR(
        "Surface shader '{}' does not compile, drawing without it:\n{}",
        meta ? meta->name : handle.ToString(), log);
  }
}

}  // namespace wiesel
