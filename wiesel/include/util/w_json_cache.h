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

#include <memory>
#include <nlohmann/json.hpp>
#include <string>

// Parsed JSON documents keyed by VFS path, so a file that is read many times is
// read and parsed once. Prefabs are the reason it exists: instantiating one
// opened and reparsed its file every single time, which a rope of twenty
// segments pays twenty times over for a document that never changed.
//
// Entries are shared and const. Nothing that reads from here may mutate the
// document, since every other holder sees the same one.
namespace wiesel::json_cache {

// The document behind a VFS path, parsed at most once per version of the file.
// Returns null when the file is missing or does not parse; the failure is
// logged and is not cached, so fixing the file and asking again works.
//
// Freshness is the file's modified time. A packed mount has no physical file
// and reports no time, which makes an entry from a .pak permanent: correct,
// because an archive cannot change under a running game.
std::shared_ptr<const nlohmann::json> Get(const std::string& virtual_path);

// Drops one entry. The asset watcher calls this so an edited file is picked up
// without waiting on the modified time, whose resolution is coarser than an
// editor save.
void Invalidate(const std::string& virtual_path);

void Clear();

// Number of documents currently held. For tests and diagnostics.
size_t Size();

}  // namespace wiesel::json_cache
