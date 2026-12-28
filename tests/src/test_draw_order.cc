
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_draw_order.h"
#include "rendering/w_ssao_kernel.h"
#include "w_test.h"

using namespace wiesel;

namespace {

int glass;
int smoke;

}  // namespace

WIESEL_TEST(BlendedMeshesAreDrawnFromFarToNear) {
  const std::vector<DrawKey> keys = {
      {2.0f, nullptr, &glass, nullptr},
      {9.0f, nullptr, &smoke, nullptr},
      {5.0f, nullptr, &glass, nullptr},
      {7.0f, nullptr, &smoke, nullptr},
      {-1.0f, nullptr, &smoke, nullptr},
  };
  DrawOrder order = OrderBackToFront(keys);
  EXPECT_TRUE(order.draws == (std::vector<uint32_t>{1, 3, 2, 0, 4}));
  // Neighbors with the same mesh go into one draw.
  EXPECT_TRUE(order.runs == (std::vector<DrawRun>{{0, 2}, {2, 2}, {4, 1}}));
}

WIESEL_TEST(EquallyFarMeshesKeepTheirOrder) {
  const std::vector<DrawKey> keys = {
      {3.0f, nullptr, &glass, &smoke},
      {3.0f, nullptr, &glass, &glass},
      {3.0f, nullptr, &glass, &smoke},
  };
  DrawOrder order = OrderBackToFront(keys);
  EXPECT_TRUE(order.draws == (std::vector<uint32_t>{0, 1, 2}));
  EXPECT_TRUE(order.runs.size() == 3);
  EXPECT_TRUE(OrderBackToFront({}).runs.empty());
}

WIESEL_TEST(SsaoLooksEvenlyInAllDirections) {
  const auto directions = SsaoDirections();
  for (size_t half : {0, 1}) {
    glm::vec3 middle(0.0f);
    for (size_t i = half; i < directions.size(); i += 2) {
      const glm::vec3 way(directions[i]);
      EXPECT_NEAR(glm::length(way), 1.0f, 1e-5f);
      EXPECT_TRUE(way.z > 0.0f);
      middle += way / static_cast<float>(directions.size() / 2);
    }
    // The middle of a half sphere is halfway up.
    EXPECT_NEAR(middle.x, 0.0f, 0.06f);
    EXPECT_NEAR(middle.y, 0.0f, 0.06f);
    EXPECT_NEAR(middle.z, 0.5f, 0.01f);
  }
  EXPECT_TRUE(SsaoDirections() == directions);
  EXPECT_TRUE(SsaoTurns() == SsaoTurns());
}
