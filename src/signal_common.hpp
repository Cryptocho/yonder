#pragma once

#include "game.hpp"

namespace yonder::signal {

inline constexpr Vec3 kBeyondBodyPosition{-14.0f, 8.0f, -48.0f};

inline void placeBeyondLandmark(SceneEntity* landmark) {
    if (!landmark) return;
    landmark->label = "冰镜星";
    landmark->position = kBeyondBodyPosition;
    landmark->radius = 14.0f;
    landmark->visible = true;
    landmark->selectable = true;
    landmark->activity = 1.0f;
}

inline void arriveBeyond(WorldState& world, SceneEntity* landmark) {
    world.beyond = true;
    for (auto& entity : world.entities) {
        entity.visible = false;
        entity.selectable = false;
        entity.activity = 0.0f;
        entity.velocity = {};
    }
    if (landmark) {
        placeBeyondLandmark(landmark);
        world.selectedTargetIndex = static_cast<int>(landmark - world.entities.data());
    }
    world.ship.position = {};
    world.ship.velocity = {};
    world.ship.yaw = 0.0f;
    world.ship.pitch = 0.0f;
    world.ship.roll = 0.0f;
    world.ship.assist = false;
}

inline void setBeyondHud(HudFrame& hud, Mode mode) {
    hud.mode = mode;
    hud.title = "视界之外";
    hud.line1 = "越过折界：冰镜星悬在陌生日蚀上方。";
    hud.line2 = "航路已成；继续自由飞行与观测。";
    hud.rows = {};
    hud.progress = 1.0f;
    hud.hints = {};
}

} // namespace yonder::signal
