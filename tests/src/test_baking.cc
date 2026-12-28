//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_utils.h"
#include "w_test.h"

using namespace wiesel;

// --- Vertices ---

WIESEL_TEST(PackedVertexKeepsItsValues) {
  Vertex3D vertex{};
  vertex.SetColor({0.2f, 0.5f, 1.0f});
  vertex.SetNormal(glm::normalize(glm::vec3(1.0f, -2.0f, 3.0f)));
  vertex.SetBone(2, 200, 0.25f);
  EXPECT_NEAR(glm::distance(vertex.Color(), glm::vec3(0.2f, 0.5f, 1.0f)), 0.0f,
              1e-3f);
  EXPECT_NEAR(glm::distance(vertex.Normal(), glm::normalize(glm::vec3(
                                                 1.0f, -2.0f, 3.0f))),
              0.0f, 1e-4f);
  EXPECT_TRUE(vertex.bone_indices[2] == 200);
  EXPECT_NEAR(vertex.bone_weights[2] / 65535.0f, 0.25f, 1e-4f);
  // How a mesh says that it has no tangents.
  EXPECT_TRUE(vertex.tangent == glm::i16vec4(0));
}
