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

#include <cmath>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

// Minimal test registry. Deliberately not a framework: these tests exist to
// pin down physics behavior that would otherwise only be checked by playing
// the game, and a dependency would be more weight than the job needs.
namespace wiesel::test {

struct TestCase {
  std::string name;
  std::function<void()> fn;
};

std::vector<TestCase>& Registry();

// Set by a failing assertion; the runner reads it after each case.
extern bool g_current_failed;
extern std::string g_current_message;

struct Registrar {
  Registrar(const std::string& name, std::function<void()> fn) {
    Registry().push_back({name, std::move(fn)});
  }
};

int RunAll(const std::vector<std::string>& names);

inline void Fail(const std::string& where, const std::string& what) {
  if (!g_current_failed) {
    g_current_failed = true;
    g_current_message = where + ": " + what;
  }
}

}  // namespace wiesel::test

#define WIESEL_TEST(name)                                             \
  static void name();                                                 \
  static ::wiesel::test::Registrar registrar_##name(#name, name);     \
  static void name()

#define WIESEL_LOCATION \
  (std::string(__FILE__) + ":" + std::to_string(__LINE__))

#define EXPECT_TRUE(cond)                                             \
  do {                                                                \
    if (!(cond)) {                                                    \
      ::wiesel::test::Fail(WIESEL_LOCATION, "expected true: " #cond); \
      return;                                                         \
    }                                                                 \
  } while (0)

#define EXPECT_NEAR(actual, expected, tolerance)                          \
  do {                                                                    \
    double a_ = (actual);                                                 \
    double e_ = (expected);                                               \
    if (std::fabs(a_ - e_) > (tolerance)) {                               \
      ::wiesel::test::Fail(WIESEL_LOCATION,                               \
                           std::string(#actual) + " = " +                 \
                               std::to_string(a_) + ", expected " +       \
                               std::to_string(e_) + " within " +          \
                               std::to_string(static_cast<double>(        \
                                   tolerance)));                          \
      return;                                                             \
    }                                                                     \
  } while (0)

#define EXPECT_LT(a, b)                                                    \
  do {                                                                     \
    double a_ = (a);                                                       \
    double b_ = (b);                                                       \
    if (!(a_ < b_)) {                                                      \
      ::wiesel::test::Fail(WIESEL_LOCATION,                                \
                           std::string(#a) + " = " + std::to_string(a_) +  \
                               " is not less than " + #b + " = " +         \
                               std::to_string(b_));                        \
      return;                                                              \
    }                                                                      \
  } while (0)

#define EXPECT_GT(a, b)                                                    \
  do {                                                                     \
    double a_ = (a);                                                       \
    double b_ = (b);                                                       \
    if (!(a_ > b_)) {                                                      \
      ::wiesel::test::Fail(WIESEL_LOCATION,                                \
                           std::string(#a) + " = " + std::to_string(a_) +  \
                               " is not greater than " + #b + " = " +      \
                               std::to_string(b_));                        \
      return;                                                              \
    }                                                                      \
  } while (0)
