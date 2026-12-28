//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_asset_links.h"

#include <array>
#include <utility>

#include "asset/w_asset_registry.h"
#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// The section of the .meta each kind is kept in.
constexpr std::array<std::pair<AssetLinks::Kind, const char*>, 4> kSections = {{
    {AssetLinks::Kind::kTexture, "textures"},
    {AssetLinks::Kind::kEmbedded, "embedded"},
    {AssetLinks::Kind::kMaterial, "materials"},
    {AssetLinks::Kind::kClip, "clips"},
}};

}  // namespace

AssetLinks::AssetLinks(const nlohmann::json& meta) {
  for (const auto& [kind, section] : kSections) {
    if (!meta.contains(section) || !meta[section].is_object()) {
      continue;
    }
    for (const auto& [name, value] : meta[section].items()) {
      if (!value.is_string()) {
        continue;
      }
      AssetHandle handle = AssetHandle::FromString(value.get<std::string>());
      if (handle.IsValid()) {
        links_[kind][name] = handle;
      }
    }
  }
}

AssetLinks AssetLinks::Read(const std::string& vfs_path) {
  AssetLinks links(AssetRegistry::ReadMetaJson(vfs_path));
  links.writable_ = Engine::vfs()->GetPhysicalPath(vfs_path).has_value();
  return links;
}

AssetHandle AssetLinks::Find(Kind kind, const std::string& name) const {
  auto names = links_.find(kind);
  if (names == links_.end()) {
    return {};
  }
  auto link = names->second.find(name);
  return link != names->second.end() ? link->second : AssetHandle{};
}

void AssetLinks::Set(Kind kind, const std::string& name,
                     const AssetHandle& handle) {
  if (!handle.IsValid() || Find(kind, name) == handle) {
    return;
  }
  links_[kind][name] = handle;
  added_[kind][name] = handle;
}

void AssetLinks::MergeInto(nlohmann::json& meta) const {
  for (const auto& [kind, section] : kSections) {
    auto names = added_.find(kind);
    if (names == added_.end()) {
      continue;
    }
    if (!meta.contains(section) || !meta[section].is_object()) {
      meta[section] = nlohmann::json::object();
    }
    for (const auto& [name, handle] : names->second) {
      meta[section][name] = handle.ToString();
    }
  }
}

bool AssetLinks::Save(const std::string& vfs_path, const AssetHandle& owner) {
  if (added_.empty()) {
    return true;
  }
  if (!writable_) {
    return false;
  }
  // Read again, the inspector may have written import settings meanwhile.
  nlohmann::json meta = AssetRegistry::ReadMetaJson(vfs_path);
  meta["handle"] = owner.ToString();
  MergeInto(meta);
  if (!AssetRegistry::WriteMetaJson(vfs_path, meta)) {
    LOG_WARN("Could not save the asset links of {}", vfs_path);
    return false;
  }
  added_.clear();
  return true;
}

}  // namespace wiesel
