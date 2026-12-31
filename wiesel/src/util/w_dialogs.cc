
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_dialogs.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_misc.h>
#include "util/w_logger.h"
#include "util/w_platform.h"

#ifndef WIESEL_PHONE
#include "nfd.h"
#endif

#include <thread>

namespace wiesel::dialogs {

#ifdef WIESEL_PHONE
// The dialogs are for making games.
void Init() {}

void OpenFileDialog(std::vector<FilterEntry> /*filters*/,
                    std::function<void(const std::string&)> fn) {
  fn("");
}

void SaveFileDialog(std::vector<FilterEntry> /*filters*/,
                    std::function<void(const std::string&)> fn) {
  fn("");
}

void SelectFolderDialog(std::function<void(const std::string&)> fn) {
  fn("");
}

void Destroy() {}
#else
// todo workaround for this main-thread requirement on Apple platform
// maybe move render things to another thread?
// Headless never calls Init, because dialogs live with the window. Quitting
// NFD without having initialized it aborts inside dbus rather than failing
// quietly, so the pairing is tracked here rather than at the call site.
static bool s_initialized = false;

void Init() {
  if (s_initialized) {
    return;
  }
  // Fails without D-Bus.
  s_initialized = NFD_Init() == NFD_OKAY;
}

void OpenFileDialog(std::vector<FilterEntry> filters,
                    std::function<void(const std::string&)> fn) {
  nfdchar_t* outPath;
  std::vector<nfdnfilteritem_t> filterList;
  nfdfiltersize_t filterCount = filters.size();
  for (int i = 0; i < filterCount; i++) {
    filterList.push_back(
        {reinterpret_cast<const nfdnchar_t*>(filters[i].name.c_str()),
         reinterpret_cast<const nfdnchar_t*>(filters[i].spec.c_str())});
  }
  nfdresult_t result = NFD_OpenDialog(
      &outPath, reinterpret_cast<const nfdfilteritem_t*>(filterList.data()),
      filterList.size(), NULL);
  if (result == NFD_OKAY) {
    auto relative = std::filesystem::relative(outPath);
    fn(relative.string());
    NFD_FreePath(outPath);
  } else {
    fn("");
  }
}

void SaveFileDialog(std::vector<FilterEntry> filters,
                    std::function<void(const std::string&)> fn) {
  nfdchar_t* outPath;
  std::vector<nfdnfilteritem_t> filterList;
  nfdfiltersize_t filterCount = filters.size();
  for (int i = 0; i < filterCount; i++) {
    filterList.push_back(
        {reinterpret_cast<const nfdnchar_t*>(filters[i].name.c_str()),
         reinterpret_cast<const nfdnchar_t*>(filters[i].spec.c_str())});
  }
  nfdresult_t result = NFD_SaveDialog(
      &outPath, reinterpret_cast<const nfdfilteritem_t*>(filterList.data()),
      filterList.size(), NULL, NULL);
  if (result == NFD_OKAY) {
    fn(std::string(outPath));
    NFD_FreePath(outPath);
  } else {
    fn("");
  }
}

void SelectFolderDialog(std::function<void(const std::string&)> fn) {
  nfdchar_t* outPath;
  nfdresult_t result = NFD_PickFolder(&outPath, NULL);
  if (result == NFD_OKAY) {
    fn(std::string(outPath));
    NFD_FreePath(outPath);
  } else {
    fn("");
  }
}

void Destroy() {
  if (!s_initialized) {
    return;
  }
  NFD_Quit();
  s_initialized = false;
}
#endif  // WIESEL_PHONE

std::string FileUrl(const std::filesystem::path& path) {
  const std::u8string text = std::filesystem::absolute(path).generic_u8string();
  std::string url = text.starts_with(u8"/") ? "file://" : "file:///";
  for (char8_t byte : text) {
    const char c = static_cast<char>(byte);
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') ||
                       std::string_view("/-_.~:").contains(c);
    url += plain ? std::string(1, c)
                 : std::format("%{:02X}", static_cast<unsigned>(byte));
  }
  return url;
}

bool ShowFolder(const std::filesystem::path& folder) {
#ifdef _WIN32
  // Windows takes the path itself, and may get letters of an address wrong.
  const std::u8string text = std::filesystem::absolute(folder).u8string();
  const std::string address(text.begin(), text.end());
#else
  const std::string address = FileUrl(folder);
#endif
  if (!SDL_OpenURL(address.c_str())) {
    LOG_WARN("Could not open {}: {}", folder.string(), SDL_GetError());
    return false;
  }
  return true;
}

}  // namespace wiesel::dialogs
