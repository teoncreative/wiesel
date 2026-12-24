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

#include "asset/w_asset_handle.h"
#include "w_snapshot_history.h"

// What the windows that edit one asset have in common.
namespace wiesel::editor {

enum class AssetWindowAction { None, Undo, Redo, Revert, Save };

// One row with the name of the asset, a mark for unsaved changes and buttons
// for the actions.
AssetWindowAction AssetWindowToolbar(const char* icon, AssetHandle handle,
                                     const SnapshotHistory& history);
// The shortcuts of the same actions. Call while the window has the focus.
AssetWindowAction AssetWindowShortcut();

enum class UnsavedAnswer { None, Save, Discard, Cancel };

// Asks what to do with unsaved changes, from the frame `open` is set until
// there is an answer. Belongs inside the window.
UnsavedAnswer UnsavedChangesPopup(bool open, AssetHandle handle);

}  // namespace wiesel::editor
