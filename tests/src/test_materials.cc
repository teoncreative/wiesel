//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// What a mesh samples and which pass draws it both come from the material it
// is drawn with. These pin the two functions the renderer derives that from.

#include "rendering/w_material.h"
#include "rendering/w_texture.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// A texture that owns no GPU state, enough to fill a slot.
std::shared_ptr<Texture> FakeTexture(bool semi_transparent = false) {
  auto texture = std::make_shared<Texture>(TextureTypeDiffuse, "");
  texture->has_semi_transparency_ = semi_transparent;
  return texture;
}

}  // namespace

WIESEL_TEST(MaterialWithoutTexturesHasNoFlags) {
  Material material;
  EXPECT_TRUE(material.GetTextureFlags() == 0);
  EXPECT_TRUE(!material.IsTransparent());
}

// A slot whose texture has not arrived yet must not be sampled.
WIESEL_TEST(MaterialFlagsFollowLoadedTextures) {
  Material material;
  material.base_texture.cached = FakeTexture();
  material.normal_map.cached = FakeTexture();

  EXPECT_TRUE(material.GetTextureFlags() ==
              (MaterialFlagHasTexture | MaterialFlagHasNormalMap));

  material.base_texture.cached = nullptr;
  EXPECT_TRUE(material.GetTextureFlags() == MaterialFlagHasNormalMap);
}

// Slot order is the descriptor binding order, and the flag bits follow it.
WIESEL_TEST(TextureSlotsAreInFlagOrder) {
  Material material;
  auto slots = material.GetTextureSlots();
  EXPECT_TRUE(slots[0] == &material.base_texture);
  EXPECT_TRUE(slots[7] == &material.opacity_map);

  material.metallic_map.cached = FakeTexture();
  for (size_t i = 0; i < slots.size(); i++) {
    bool flagged = (material.GetTextureFlags() & (1u << i)) != 0;
    EXPECT_TRUE(flagged == (slots[i]->cached != nullptr));
  }
}

WIESEL_TEST(OpaqueColorTextureKeepsMaterialOpaque) {
  Material material;
  material.base_texture.cached = FakeTexture();
  EXPECT_TRUE(!material.IsTransparent());
}

WIESEL_TEST(PartialAlphaColorTextureMakesMaterialTransparent) {
  Material base;
  base.base_texture.cached = FakeTexture(true);
  EXPECT_TRUE(base.IsTransparent());

  Material albedo;
  albedo.albedo_map.cached = FakeTexture(true);
  EXPECT_TRUE(albedo.IsTransparent());
}

WIESEL_TEST(OpacityMapMakesMaterialTransparent) {
  Material material;
  material.base_texture.cached = FakeTexture();
  material.opacity_map.cached = FakeTexture();
  EXPECT_TRUE(material.IsTransparent());
}

// The shader slot and its default input live in the .wmat.
WIESEL_TEST(MaterialKeepsItsSurfaceShader) {
  Material material;
  material.surface_shader =
      AssetHandle::FromString("0b0c1d2e-3f40-4a5b-8c6d-7e8f90a1b2c3");
  material.SetShaderParams({1.0f, 0.5f, 0.0f, 2.0f});

  std::shared_ptr<Material> loaded =
      Material::Deserialize(material.Serialize());
  EXPECT_TRUE(loaded->surface_shader == material.surface_shader);
  EXPECT_NEAR(loaded->GetShaderParams().y, 0.5f, 1e-6f);
  EXPECT_NEAR(loaded->GetShaderParams().w, 2.0f, 1e-6f);

  // A plain material stays as small on disk as it was.
  nlohmann::json plain = Material().Serialize();
  EXPECT_TRUE(!plain.contains("shader"));
  EXPECT_TRUE(!plain.contains("shader_params"));
}

// What a script sets on one entity reaches the instance data without the
// material being involved.
WIESEL_TEST(InstanceShaderParamsAreItsOwn) {
  MaterialInstance instance;
  EXPECT_TRUE(instance.GetResolvedProps().shader_params == glm::vec4(0.0f));

  instance.SetShaderParams({0.25f, 0.0f, 0.0f, 1.0f});
  EXPECT_NEAR(instance.GetResolvedProps().shader_params.x, 0.25f, 1e-6f);

  instance.ClearOverride("shader_params");
  EXPECT_TRUE(instance.GetResolvedProps().shader_params == glm::vec4(0.0f));
}

// A material without any translucent texture can still ask to be blended,
// which is what lets a tint or a surface shader fade it.
WIESEL_TEST(MaterialCanAskForTheTransparentPass) {
  Material material;
  EXPECT_TRUE(!material.IsTransparent());
  EXPECT_TRUE(!material.Serialize().contains("transparent"));

  material.transparent = true;
  EXPECT_TRUE(material.IsTransparent());
  std::shared_ptr<Material> loaded =
      Material::Deserialize(material.Serialize());
  EXPECT_TRUE(loaded->transparent);
  EXPECT_TRUE(loaded->IsTransparent());
}
