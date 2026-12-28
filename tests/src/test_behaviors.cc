
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "behavior/w_native_behavior.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// Writes down when it ends, and whether its entity was still whole then.
class Mortal : public NativeBehavior {
 public:
  Mortal(Entity entity, std::vector<std::string>& log,
         entt::entity takes_along = entt::null)
      : NativeBehavior(entity, "Mortal"),
        log_(log),
        takes_along_(takes_along) {}

  ~Mortal() override { log_.push_back("freed"); }

  void OnDestroy() override {
    log_.push_back(HasComponent<TransformComponent>() ? "ended" : "too late");
    if (takes_along_ != entt::null) {
      scene()->RemoveEntity(takes_along_);
    }
  }

 private:
  std::vector<std::string>& log_;
  entt::entity takes_along_;
};

using Log = std::vector<std::string>;

Entity MakeMortal(Scene& scene, Log& log,
                  entt::entity takes_along = entt::null) {
  Entity entity = scene.CreateEntity("mortal");
  entity.AddComponent<BehaviorsComponent>().AddBehavior<Mortal>(entity, log,
                                                                takes_along);
  return entity;
}

void Start(Entity entity) {
  for (auto& [name, behavior] :
       entity.GetComponent<BehaviorsComponent>().behaviors_) {
    behavior->OnUpdate(0.0f);
  }
}

}  // namespace

WIESEL_TEST(BehaviorEndsWithItsEntity) {
  Scene scene;
  Log log;
  Entity entity = MakeMortal(scene, log);
  Start(entity);
  scene.RemoveEntity(entity.handle());
  EXPECT_TRUE(log.empty());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(log == (Log{"ended", "freed"}));
}

WIESEL_TEST(BehaviorEndsWithItsScene) {
  Log log;
  {
    Scene scene;
    Start(MakeMortal(scene, log));
    Start(MakeMortal(scene, log));
    // The scene does it again when it goes, which must not reach them twice.
    scene.EndBehaviors();
  }
  // All of them end before the first one is gone.
  EXPECT_TRUE(log == (Log{"ended", "ended", "freed", "freed"}));
}

WIESEL_TEST(BehaviorThatNeverStartedIsOnlyFreed) {
  Scene scene;
  Log log;
  Entity entity = MakeMortal(scene, log);
  scene.RemoveEntity(entity.handle());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(log == (Log{"freed"}));
}

WIESEL_TEST(WhatAnEndingBehaviorDestroysEndsInTheSameFrame) {
  Scene scene;
  Log log;
  Entity other = MakeMortal(scene, log);
  Entity entity = MakeMortal(scene, log, other.handle());
  Start(other);
  Start(entity);
  scene.RemoveEntity(entity.handle());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(log == (Log{"ended", "ended", "freed", "freed"}));
  EXPECT_TRUE(!scene.GetRegistry().valid(other.handle()));
}
