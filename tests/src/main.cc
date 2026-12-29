//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_component_serializer.h"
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

// Every test, or those with one of `names` in their name.
int RunAll(const std::vector<std::string>& names) {
  int passed = 0;
  int failed = 0;

  for (TestCase& test : Registry()) {
    if (!names.empty() &&
        std::ranges::none_of(names, [&](const std::string& name) {
          return test.name.find(name) != std::string::npos;
        })) {
      continue;
    }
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

int main(int argc, char** argv) {
  // Engine::InitEngine normally does this, and tests do not call it. Without
  // it the serializer registry is empty, and DeserializeAll skips every
  // component in silence rather than failing: an entity deserialized in a test
  // comes back with nothing on it and nothing to say why.
  wiesel::InitializeComponentSerializers();
  return wiesel::test::RunAll({argv + 1, argv + argc});
}
