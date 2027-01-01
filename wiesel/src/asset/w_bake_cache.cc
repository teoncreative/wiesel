//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_bake_cache.h"

#include <zstd.h>

#include "util/w_git.h"
#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

namespace fs = std::filesystem;

constexpr char kMagic[4] = {'W', 'B', 'A', 'K'};
// Of the file around the data. Every kind of asset has its own on top.
constexpr uint32_t kFileVersion = 1;
// Fast to write, and level 9 saves only a few percent more.
constexpr int kCompressionLevel = 3;

// A file the baked data was made from, as it was then. Size and time are
// looked at first, so most of the time nothing has to be read.
struct Source {
  std::string path;
  uint64_t size = 0;
  int64_t modified = 0;
  uint64_t hash = 0;
};

struct Header {
  BakeKey key;
  std::vector<Source> sources;
};

int64_t ModifiedTime(const fs::path& path) {
  std::error_code error;
  const fs::file_time_type time = fs::last_write_time(path, error);
  return error ? 0 : time.time_since_epoch().count();
}

std::optional<Source> DescribeSource(const std::string& vfs_path) {
  std::optional<fs::path> physical = Engine::vfs()->GetPhysicalPath(vfs_path);
  VfsFile file = Engine::vfs()->Open(vfs_path);
  if (!physical || !file) {
    return std::nullopt;
  }
  return Source{vfs_path, file.Size(), ModifiedTime(*physical),
                HashBytes(file.Data(), file.Size())};
}

enum class SourceState {
  kSame,
  kTouched,  // another time, but still the same content
  kChanged,
};

SourceState CompareSource(Source& source) {
  std::optional<fs::path> physical =
      Engine::vfs()->GetPhysicalPath(source.path);
  if (!physical) {
    // Exported. What is in an archive was baked for it.
    return SourceState::kSame;
  }
  std::error_code error;
  if (fs::file_size(*physical, error) != source.size || error) {
    return SourceState::kChanged;
  }
  if (ModifiedTime(*physical) == source.modified) {
    return SourceState::kSame;
  }
  std::optional<Source> now = DescribeSource(source.path);
  if (!now || now->hash != source.hash) {
    return SourceState::kChanged;
  }
  source.modified = now->modified;
  return SourceState::kTouched;
}

void WriteHeader(BakeWriter& writer, const Header& header) {
  writer.WriteBytes(kMagic, sizeof(kMagic));
  writer.Write(kFileVersion);
  writer.Write(header.key.version);
  writer.Write(header.key.settings);
  writer.Write(static_cast<uint64_t>(header.sources.size()));
  for (const Source& source : header.sources) {
    writer.Write(source.path);
    writer.Write(source.size);
    writer.Write(source.modified);
    writer.Write(source.hash);
  }
}

bool ReadHeader(BakeReader& reader, Header& header) {
  char magic[4] = {};
  uint32_t file_version = 0;
  reader.ReadBytes(magic, sizeof(magic));
  reader.Read(file_version);
  if (reader.Failed() || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0 ||
      file_version != kFileVersion) {
    return false;
  }
  reader.Read(header.key.version);
  reader.Read(header.key.settings);
  header.sources.resize(reader.ReadCount(sizeof(uint32_t)));
  for (Source& source : header.sources) {
    reader.Read(source.path);
    reader.Read(source.size);
    reader.Read(source.modified);
    reader.Read(source.hash);
  }
  return !reader.Failed();
}

std::vector<uint8_t> MakeBakedFile(const Header& header, const uint8_t* packed,
                                   size_t packed_size) {
  BakeWriter writer;
  WriteHeader(writer, header);
  writer.WriteBytes(packed, packed_size);
  return writer.Take();
}

bool WriteBakedFile(const std::string& path, const Header& header,
                    const uint8_t* packed, size_t packed_size) {
  const std::vector<uint8_t> content =
      MakeBakedFile(header, packed, packed_size);
  return Engine::vfs()->WriteFileAtOnce(path, content.data(), content.size());
}

// Empty when it does not work, which is reported for `path`.
std::vector<uint8_t> Compress(const std::vector<uint8_t>& data,
                              const std::string& path) {
  std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context(
      ZSTD_createCCtx(), &ZSTD_freeCCtx);
  ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel,
                         kCompressionLevel);
  ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1);
  std::vector<uint8_t> packed(ZSTD_compressBound(data.size()));
  const size_t size = ZSTD_compress2(context.get(), packed.data(),
                                     packed.size(), data.data(), data.size());
  if (ZSTD_isError(size)) {
    LOG_WARN("Could not compress {}: {}", path, ZSTD_getErrorName(size));
    return {};
  }
  packed.resize(size);
  return packed;
}

// An opened baked file whose sources are still the ones it was made from.
struct Entry {
  VfsFile file;
  Header header;
  size_t data_offset = 0;
};

std::optional<Entry> OpenFresh(const AssetHandle& handle, const BakeKey& key) {
  const std::string path = BakeCache::PathOf(handle);
  if (!Engine::vfs()->FileExists(path)) {
    return std::nullopt;
  }
  Entry entry{Engine::vfs()->Open(path), {}};
  if (!entry.file) {
    return std::nullopt;
  }
  BakeReader reader(entry.file.Data(), entry.file.Size());
  Header& header = entry.header;
  if (!ReadHeader(reader, header) || header.key.version != key.version ||
      header.key.settings != key.settings) {
    return std::nullopt;
  }
  entry.data_offset = reader.Position();
  bool touched = false;
  for (Source& source : header.sources) {
    const SourceState state = CompareSource(source);
    if (state == SourceState::kChanged) {
      return std::nullopt;
    }
    touched |= state == SourceState::kTouched;
  }
  if (touched) {
    WriteBakedFile(path, header, entry.file.Data() + entry.data_offset,
                   entry.file.Size() - entry.data_offset);
  }
  return entry;
}

}  // namespace

uint64_t HashBytes(const void* data, size_t size, uint64_t seed) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  uint64_t hash = seed;
  for (size_t i = 0; i < size; i++) {
    hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
  }
  return hash;
}

std::string BakeCache::PathOf(const AssetHandle& handle) {
  return kMount + handle.ToString() + ".wbake";
}

void BakeCache::MountFor(const fs::path& assets_dir) {
  VirtualFileSystem& vfs = *Engine::vfs();
  vfs.Unmount(kMount);
  const fs::path folder = fs::absolute(assets_dir).parent_path() / "cache";
  if (!CreateGeneratedFolder(folder)) {
    LOG_WARN("Assets are not baked, there is no writing to {}",
             folder.string());
    return;
  }
  vfs.Mount(kMount, folder);
}

bool BakeCache::IsWritable() {
  return Engine::vfs()->ResolvePhysicalPath(kMount + std::string("x"))
      .has_value();
}

bool BakeCache::Has(const AssetHandle& handle) {
  return Engine::vfs()->FileExists(PathOf(handle));
}

std::optional<fs::path> BakeCache::PhysicalPathOf(const AssetHandle& handle) {
  return Engine::vfs()->GetPhysicalPath(PathOf(handle));
}

std::optional<std::vector<std::string>> BakeCache::FreshSources(
    const AssetHandle& handle, const BakeKey& key) {
  std::optional<Entry> entry = OpenFresh(handle, key);
  if (!entry) {
    return std::nullopt;
  }
  std::vector<std::string> paths;
  for (Source& source : entry->header.sources) {
    paths.push_back(std::move(source.path));
  }
  return paths;
}

std::optional<std::vector<uint8_t>> BakeCache::Load(const AssetHandle& handle,
                                                    const BakeKey& key) {
  PROFILE_ZONE_SCOPED();
  std::optional<Entry> entry = OpenFresh(handle, key);
  if (!entry) {
    return std::nullopt;
  }
  const std::string path = PathOf(handle);
  const uint8_t* packed = entry->file.Data() + entry->data_offset;
  const size_t packed_size = entry->file.Size() - entry->data_offset;
  const unsigned long long size = ZSTD_getFrameContentSize(packed, packed_size);
  if (size == ZSTD_CONTENTSIZE_UNKNOWN || size == ZSTD_CONTENTSIZE_ERROR) {
    LOG_WARN("The baked file {} is broken", path);
    return std::nullopt;
  }
  std::vector<uint8_t> data(size);
  const size_t result =
      ZSTD_decompress(data.data(), data.size(), packed, packed_size);
  if (ZSTD_isError(result) || result != size) {
    LOG_WARN("The baked file {} is broken: {}", path,
             ZSTD_getErrorName(result));
    return std::nullopt;
  }
  return data;
}

bool BakeCache::Store(const AssetHandle& handle, const BakeKey& key,
                      const std::vector<std::string>& sources,
                      const std::vector<uint8_t>& data) {
  PROFILE_ZONE_SCOPED();
  const std::string path = PathOf(handle);
  if (!IsWritable()) {
    return false;
  }
  Header header{key, {}};
  for (const std::string& source : sources) {
    std::optional<Source> description = DescribeSource(source);
    if (!description) {
      return false;
    }
    header.sources.push_back(std::move(*description));
  }

  const std::vector<uint8_t> packed = Compress(data, path);
  return !packed.empty() &&
         WriteBakedFile(path, header, packed.data(), packed.size());
}

bool BakeCache::WriteCopy(const AssetHandle& handle, const BakeKey& key,
                          const std::vector<uint8_t>& data,
                          const fs::path& file) {
  const std::optional<Entry> entry = OpenFresh(handle, key);
  const std::vector<uint8_t> packed = Compress(data, file.string());
  if (!entry || packed.empty()) {
    return false;
  }
  const std::vector<uint8_t> content =
      MakeBakedFile(entry->header, packed.data(), packed.size());
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(content.data()),
            static_cast<std::streamsize>(content.size()));
  return out.good();
}

}  // namespace wiesel
