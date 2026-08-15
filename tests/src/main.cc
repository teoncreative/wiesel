//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_application.h"
#include "w_test.h"

// The engine links against an application supplied by the executable. Tests
// drive subsystems directly and never call Engine::InitApplication, so this
// exists only to satisfy the linker.
namespace wiesel {
Application* CreateApp() {
  return nullptr;
}
}  // namespace wiesel

namespace wiesel::test {

std::vector<TestCase>& Registry() {
  static std::vector<TestCase> registry;
  return registry;
}

bool g_current_failed = false;
std::string g_current_message;

int RunAll() {
  int passed = 0;
  int failed = 0;

  for (TestCase& test : Registry()) {
    g_current_failed = false;
    g_current_message.clear();

    test.fn();

    if (g_current_failed) {
      failed++;
      std::cout << "FAIL  " << test.name << "\n      "
                << g_current_message << std::endl;
    } else {
      passed++;
      std::cout << "ok    " << test.name << std::endl;
    }
  }

  std::cout << "\n" << passed << " passed, " << failed << " failed"
            << std::endl;
  return failed == 0 ? 0 : 1;
}

}  // namespace wiesel::test

int main() {
  return wiesel::test::RunAll();
}
