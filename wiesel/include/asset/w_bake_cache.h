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

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "asset/w_asset_handle.h"

namespace wiesel {

// What the baked form of an asset was made with. Another version or other
// settings make it useless, as does a change of its source files.
struct BakeKey {
  uint32_t version = 0;
  uint64_t settings = 0;
};

// Keeps the baked form of assets: what is left to do before an asset can go to
// the GPU, done once. One file per asset, named after its handle, under
// cache://. While a game is worked on that is the folder "cache" next to its
// assets, which can be deleted at any time. An exported game has the same
// files in its archive, usually without the sources they were made from.
class BakeCache {
 public:
  static constexpr const char* kMount = "cache://";

  static std::string PathOf(const AssetHandle& handle);

  // Makes the cache of the assets in `assets_dir` the current one.
  static void MountFor(const std::filesystem::path& assets_dir);

  // The data stored for an asset, or nothing when it has to be baked (again).
  static std::optional<std::vector<uint8_t>> Load(const AssetHandle& handle,
                                                  const BakeKey& key);

  // The files the stored data was made from, if Load would return it. Does not
  // read the data itself.
  static std::optional<std::vector<std::string>> FreshSources(
      const AssetHandle& handle, const BakeKey& key);

  // Stores the data made from the files at `sources`. Does nothing without a
  // cache to write to.
  static bool Store(const AssetHandle& handle, const BakeKey& key,
                    const std::vector<std::string>& sources,
                    const std::vector<uint8_t>& data);

  // Writes other data for an asset into a file like the ones of the cache, for
  // an export that wants it smaller.
  static bool WriteCopy(const AssetHandle& handle, const BakeKey& key,
                        const std::vector<uint8_t>& data,
                        const std::filesystem::path& file);

  // Whether there is a cache to store to.
  static bool IsWritable();

  // Whether there is a file for the asset at all.
  static bool Has(const AssetHandle& handle);

  // Where the file of an asset is on disk. Nothing in an exported game.
  static std::optional<std::filesystem::path> PhysicalPathOf(
      const AssetHandle& handle);
};

// FNV-1a, to put settings into a key and to compare files.
uint64_t HashBytes(const void* data, size_t size,
                   uint64_t seed = 0xcbf29ce484222325ULL);

// Writes plain values one after another.
class BakeWriter {
 public:
  template <typename T>
  void Write(const T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    WriteBytes(&value, sizeof(T));
  }

  void Write(const std::string& text) {
    Write(static_cast<uint32_t>(text.size()));
    WriteBytes(text.data(), text.size());
  }

  template <typename T>
  void Write(const std::vector<T>& values) {
    static_assert(std::is_trivially_copyable_v<T>);
    Write(static_cast<uint64_t>(values.size()));
    WriteBytes(values.data(), values.size() * sizeof(T));
  }

  void WriteBytes(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    data_.insert(data_.end(), bytes, bytes + size);
  }

  std::vector<uint8_t> Take() { return std::move(data_); }

 private:
  std::vector<uint8_t> data_;
};

// Reads what BakeWriter wrote. Past the end, or after a size that cannot be,
// it reads nothing any more and Failed() is true.
class BakeReader {
 public:
  BakeReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

  explicit BakeReader(const std::vector<uint8_t>& data)
      : BakeReader(data.data(), data.size()) {}

  template <typename T>
  void Read(T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    ReadBytes(&value, sizeof(T));
  }

  void Read(std::string& text) {
    uint32_t size = 0;
    Read(size);
    if (CanRead(size, 1)) {
      text.assign(reinterpret_cast<const char*>(data_ + position_), size);
      position_ += size;
    }
  }

  template <typename T>
  void Read(std::vector<T>& values) {
    static_assert(std::is_trivially_copyable_v<T>);
    values.resize(ReadCount(sizeof(T)));
    ReadBytes(values.data(), values.size() * sizeof(T));
  }

  // The number of things that follow, each of at least `element_size` bytes.
  size_t ReadCount(size_t element_size) {
    uint64_t count = 0;
    Read(count);
    return CanRead(count, element_size) ? static_cast<size_t>(count) : 0;
  }

  void ReadBytes(void* out, size_t size) {
    if (size > 0 && CanRead(size, 1)) {
      std::memcpy(out, data_ + position_, size);
      position_ += size;
    }
  }

  bool Failed() const { return failed_; }

  size_t Position() const { return position_; }

 private:
  bool CanRead(uint64_t count, size_t element_size) {
    if (failed_ || count > (size_ - position_) / element_size) {
      failed_ = true;
    }
    return !failed_;
  }

  const uint8_t* data_;
  size_t size_;
  size_t position_ = 0;
  bool failed_ = false;
};

}  // namespace wiesel
