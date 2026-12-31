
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
#include "util/w_logger.h"

#include "nfd.h"

#include <thread>

namespace wiesel::dialogs {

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

}  // namespace wiesel::dialogs