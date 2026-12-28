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

#include "rendering/w_renderer.h"
#include "w_engine.h"

namespace wiesel {

// Gathers the GPU uploads a loader makes on its thread into one submission,
// through a command pool of the thread's own. Inside another upload on the
// same thread it joins that one. Without a renderer, as in a headless run,
// it does nothing: the loader then stops at the CPU side of the asset.
// TOCHECK: every texture and model upload goes through this, and it has only
// run headless, where it does nothing. Check a cold load with validation on.
class ScopedAssetUpload {
 public:
  ScopedAssetUpload() : renderer_(Engine::renderer()) {
    if (!renderer_ || Renderer::HasThreadCommandPool()) {
      return;
    }
    pool_ = renderer_->CreateTransientCommandPool();
    Renderer::SetThreadCommandPool(pool_);
    renderer_->BeginBatchUpload();
  }

  ~ScopedAssetUpload() { Submit(); }

  ScopedAssetUpload(const ScopedAssetUpload&) = delete;
  ScopedAssetUpload& operator=(const ScopedAssetUpload&) = delete;

  // Sends what was gathered and waits for it. The destructor does the same.
  void Submit() {
    if (pool_ == VK_NULL_HANDLE) {
      return;
    }
    renderer_->EndBatchUpload();
    Renderer::SetThreadCommandPool(VK_NULL_HANDLE);
    vkDestroyCommandPool(renderer_->GetLogicalDevice(), pool_, nullptr);
    pool_ = VK_NULL_HANDLE;
  }

 private:
  std::shared_ptr<Renderer> renderer_;
  VkCommandPool pool_ = VK_NULL_HANDLE;
};

}  // namespace wiesel
