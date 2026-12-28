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

#include <map>
#include <nlohmann/json.hpp>
#include <string>

#include "asset/w_asset_handle.h"

namespace wiesel {

// Which assets a model file means by the names inside it: a texture by its
// file name, a material or a clip by the name it was exported with. Importing
// the model resolves each name once and keeps the handle in the model's
// .meta. From then on only the handle counts, so the files can be renamed and
// moved.
class AssetLinks {
 public:
  enum class Kind {
    kTexture,   // a file next to the model
    kEmbedded,  // a texture inside the model, "texture_0"
    kMaterial,
    kClip,
  };

  AssetLinks() = default;
  explicit AssetLinks(const nlohmann::json& meta);

  // The links of the asset at `vfs_path`, in a folder or an archive.
  static AssetLinks Read(const std::string& vfs_path);

  // Invalid when the name was not linked yet.
  AssetHandle Find(Kind kind, const std::string& name) const;
  bool HasAny(Kind kind) const { return links_.contains(kind); }
  void Set(Kind kind, const std::string& name, const AssetHandle& handle);

  // Whether new names can be linked. An archive only has the links it was
  // exported with.
  bool IsWritable() const { return writable_; }

  // Puts what was set since the links were read into `meta` and leaves the
  // rest of it alone.
  void MergeInto(nlohmann::json& meta) const;

  // Writes what was set to the .meta of the asset, if anything was.
  bool Save(const std::string& vfs_path, const AssetHandle& owner);

 private:
  using Names = std::map<std::string, AssetHandle>;

  std::map<Kind, Names> links_;
  std::map<Kind, Names> added_;
  bool writable_ = false;
};

}  // namespace wiesel
