//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
// One registry describes every component: how to find it on an entity, add
// and remove it, and what it saves as. Scene files, the editor and undo all
// go through it, so these run over every entry instead of naming components.

#include "core/w_reflect_init.h"
#include "rendering/w_camera.h"
#include "scene/w_component_registry.h"
#include "scene/w_components.h"
#include "scene/w_scene.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// Scripts need the script engine, which tests do not start.
bool RunsHeadless(const ComponentType& type) {
  return type.key != "Behaviors";
}

}  // namespace

WIESEL_TEST(RegistryKnowsEachComponentThreeWays) {
  EXPECT_TRUE(ComponentRegistry::All().size() >= 30);
  for (const ComponentType& type : ComponentRegistry::All()) {
    EXPECT_TRUE(ComponentRegistry::Find(type.key) == &type);
    EXPECT_TRUE(ComponentRegistry::FindByTypeName(type.type_name) == &type);
    EXPECT_TRUE(ComponentRegistry::FindById(type.type_id) == &type);
    // The name scripts and reflection use: the bare class name.
    EXPECT_TRUE(type.type_name.find(':') == std::string::npos);
    EXPECT_TRUE(type.type_name.ends_with("Component"));
  }
  EXPECT_TRUE(ComponentRegistry::Find<CameraComponent>()->key == "Camera");
  EXPECT_TRUE(ComponentRegistry::Find("NoSuchComponent") == nullptr);
}

WIESEL_TEST(EveryComponentCanBeAddedSavedAndRemoved) {
  for (const ComponentType& type : ComponentRegistry::All()) {
    if (!RunsHeadless(type)) {
      continue;
    }
    Scene scene;
    Entity entity = scene.CreateEntity("entity");
    if (type.always_present) {
      EXPECT_TRUE(type.has(entity));
      EXPECT_TRUE(ComponentRegistry::Serialize(entity, type).has_value());
      continue;
    }

    EXPECT_TRUE(!type.has(entity));
    EXPECT_TRUE(!ComponentRegistry::Serialize(entity, type).has_value());
    type.add(entity);
    EXPECT_TRUE(type.has(entity));
    auto saved = ComponentRegistry::Serialize(entity, type);
    EXPECT_TRUE(saved.has_value());

    type.remove(entity);
    EXPECT_TRUE(!type.has(entity));
    // Removing what is not there is fine.
    type.remove(entity);

    // A saved form brings it back as it was, nothing takes it away.
    ComponentRegistry::Restore(entity, type, saved, &scene);
    EXPECT_TRUE(type.has(entity));
    if (ComponentRegistry::Serialize(entity, type) != saved) {
      test::Fail(WIESEL_LOCATION, type.key + " does not save as it loaded");
    }
    ComponentRegistry::Restore(entity, type, std::nullopt, &scene);
    EXPECT_TRUE(!type.has(entity));
  }
}

// What is saved with the entity itself is not saved again under a key.
WIESEL_TEST(EntityHeaderComponentsStayOutOfTheComponentList) {
  Scene scene;
  Entity entity = scene.CreateEntity("named");
  nlohmann::json saved;
  ComponentRegistry::SerializeAll(entity, saved);
  EXPECT_TRUE(saved.contains("Transform"));
  EXPECT_TRUE(!saved.contains("Tag"));

  // Loading a key by that name does not touch it either.
  ComponentRegistry::DeserializeAll(entity, {{"Tag", {{"name", "other"}}}},
                                    &scene);
  EXPECT_TRUE(entity.GetName() == "named");
}

// A restored component is built anew, so a value its saved form leaves out
// is back at its default instead of keeping what the live one had.
WIESEL_TEST(RestoreStartsFromADefaultComponent) {
  Scene scene;
  Entity entity = scene.CreateEntity("camera");
  const ComponentType& type = *ComponentRegistry::Find<CameraComponent>();
  type.add(entity);
  entity.GetComponent<CameraComponent>().field_of_view = 25.0f;

  nlohmann::json saved = *ComponentRegistry::Serialize(entity, type);
  saved.erase("field_of_view");
  ComponentRegistry::Restore(entity, type, saved, &scene);
  EXPECT_NEAR(entity.GetComponent<CameraComponent>().field_of_view, 60.0f,
              1e-6f);
  // And it can render: the aspect follows the viewport it was saved with.
  auto& camera = entity.GetComponent<CameraComponent>();
  EXPECT_NEAR(camera.aspect_ratio,
              camera.viewport_size.x / camera.viewport_size.y, 1e-6f);
}

// The fields a type is reflected with hang off the same entry.
WIESEL_TEST(ReflectedFieldsAreReachedThroughTheEntry) {
  InitializeReflection();
  reflect::TypeHandle camera =
      ComponentRegistry::Find<CameraComponent>()->Reflection();
  EXPECT_TRUE(static_cast<bool>(camera));
  EXPECT_TRUE(static_cast<bool>(reflect::FindField(camera, "field_of_view")));
}
