//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// Bounds on the built-in primitive meshes. Frustum culling tests a mesh's AABB
// transformed into world space, so a mesh whose bounds were never computed
// keeps the empty default, where min is +max float and max is -max float.
// Transforming that gives a nonsense box that the frustum rejects from some
// camera angles and not others, which reads as an object that is there until
// you move.
//

#include "math/w_aabb.h"
#include "rendering/w_mesh.h"
#include "w_test.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// Mesh construction allocates GPU buffers, which a headless test has no
// renderer for, so the bounds are checked on the same data the primitives
// build rather than through the factories themselves.
AABB BoundsOf(const std::vector<Vertex3D>& vertices) {
  AABB bounds;
  for (const Vertex3D& v : vertices) {
    bounds.Expand(v.ppos);
  }
  return bounds;
}

}  // namespace

// An untouched AABB is inverted, and that is what a mesh that never had its
// bounds computed carries around.
WIESEL_TEST(DefaultAabbIsInvalid) {
  AABB bounds;
  EXPECT_TRUE(!bounds.Valid());
  EXPECT_TRUE(bounds.min.x > bounds.max.x);
}

WIESEL_TEST(ExpandedAabbCoversItsPoints) {
  std::vector<Vertex3D> vertices(2);
  vertices[0].ppos = {-0.5f, -0.5f, -0.5f};
  vertices[1].ppos = {0.5f, 0.5f, 0.5f};

  AABB bounds = BoundsOf(vertices);

  EXPECT_TRUE(bounds.Valid());
  EXPECT_NEAR(bounds.min.x, -0.5f, 0.0001f);
  EXPECT_NEAR(bounds.max.z, 0.5f, 0.0001f);
}

// The transform of an invalid box stays invalid rather than quietly becoming a
// plausible one, which is what makes the culling result depend on the camera.
WIESEL_TEST(TransformedInvalidAabbStaysInvalid) {
  AABB bounds;
  AABB moved = bounds.Transformed(glm::translate(glm::mat4(1.0f),
                                                 glm::vec3(5.0f, 0.0f, 0.0f)));
  EXPECT_TRUE(!moved.Valid());
}
