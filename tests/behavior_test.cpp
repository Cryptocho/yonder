#include "game.hpp"

#include <array>
#include <cmath>
#include <stdexcept>

namespace {

[[nodiscard]] bool near(float a, float b, float epsilon = 1.0e-3f) {
    return std::abs(a - b) <= epsilon;
}

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void testTargetCycling() {
    std::array<yonder::SceneEntity, 4> entities{{
        {.id = "first", .label = "first", .visible = true, .selectable = true},
        {.id = "hidden", .label = "hidden", .visible = false, .selectable = true},
        {.id = "disabled", .label = "disabled", .visible = true, .selectable = false},
        {.id = "last", .label = "last", .position = {0, 0, -20}, .visible = true, .selectable = true},
    }};
    yonder::WorldState world;
    world.entities = entities;

    expect(yonder::cycleTarget(world, 1), "initial target cycle");
    expect(world.selectedTargetIndex == 0, "first selectable target");
    expect(yonder::cycleTarget(world, 1), "skip ineligible targets");
    expect(world.selectedTargetIndex == 3, "next selectable target");
    expect(yonder::cycleTarget(world, 1), "forward target wrap");
    expect(world.selectedTargetIndex == 0, "wrapped to first target");
    expect(yonder::cycleTarget(world, -1), "reverse target wrap");
    expect(world.selectedTargetIndex == 3, "wrapped to last target");
    expect(near(world.targetDistance, 20.0f), "target range refreshed");

    entities[0].selectable = false;
    entities[3].visible = false;
    expect(!yonder::cycleTarget(world, 1), "no eligible targets");
    expect(world.selectedTargetIndex == -1, "clear invalid target");
    expect(std::isinf(world.targetDistance), "clear invalid target range");
}

void testDeterministicManualFlight() {
    yonder::WorldState a;
    yonder::WorldState b;
    yonder::InputFrame input;
    input.down[static_cast<std::size_t>(yonder::Action::Forward)] = true;
    input.down[static_cast<std::size_t>(yonder::Action::YawRight)] = true;

    for (int i = 0; i < 60; ++i) {
        yonder::advanceFlight(a, input, 1.0f / 60.0f);
        yonder::advanceFlight(b, input, 1.0f / 60.0f);
    }
    expect(near(a.ship.position.x, b.ship.position.x), "deterministic x");
    expect(near(a.ship.position.y, b.ship.position.y), "deterministic y");
    expect(near(a.ship.position.z, b.ship.position.z), "deterministic z");
    expect(near(a.ship.velocity.z, b.ship.velocity.z), "deterministic velocity");
    expect(a.ship.position.z < -1.0f, "forward thrust moves forward");
    expect(a.ship.yaw > 0.0f, "yaw input turns right");
}

void testRollRotatesLateralFlightAxes() {
    yonder::WorldState world;
    world.ship.roll = 1.57079632679f;
    yonder::InputFrame input;
    input.down[static_cast<std::size_t>(yonder::Action::StrafeRight)] = true;
    yonder::advanceFlight(world, input, 0.1f);
    expect(world.ship.position.y < 0.0f, "roll rotates strafe axis");
    expect(near(world.ship.position.x, 0.0f), "rolled strafe leaves x axis");
}

void testApproachAssistStopsAtWorkingRange() {
    std::array<yonder::SceneEntity, 1> entities{{
        {.id = "station", .label = "station", .position = {0, 0, -300},
         .visible = true, .selectable = true},
    }};
    yonder::WorldState world;
    world.entities = entities;
    world.selectedTargetIndex = 0;

    yonder::InputFrame input;
    input.pressed[static_cast<std::size_t>(yonder::Action::ToggleAssist)] = true;
    constexpr float dt = 1.0f / 60.0f;
    for (int i = 0; i < 900; ++i) {
        yonder::advanceFlight(world, input, dt);
        input.pressed[static_cast<std::size_t>(yonder::Action::ToggleAssist)] = false;
    }

    expect(world.ship.assist, "approach assist remains engaged");
    expect(std::abs(world.targetDistance - (yonder::kTargetAcquireRangeUnits - 1.0f)) < 0.2f,
           "approach assist stops one unit inside working range");
    expect(world.targetDistance <= yonder::kTargetAcquireRangeUnits,
           "approach assist remains in interaction range");
    const float speed = std::sqrt(world.ship.velocity.x * world.ship.velocity.x +
                                  world.ship.velocity.y * world.ship.velocity.y +
                                  world.ship.velocity.z * world.ship.velocity.z);
    expect(speed < 0.5f, "approach assist settles to rest");
}

void testWorldStepsMovingEntities() {
    std::array<yonder::SceneEntity, 1> entities{{
        {.id = "traffic", .label = "traffic", .position = {1, 2, 3}, .velocity = {4, -2, 1}},
    }};
    yonder::WorldState world;
    world.entities = entities;
    yonder::advanceWorld(world, 0.5f);
    expect(near(world.simulationTime, 0.5f), "simulation time advances");
    expect(near(entities[0].position.x, 3.0f), "traffic x advances");
    expect(near(entities[0].position.y, 1.0f), "traffic y advances");
    expect(near(entities[0].position.z, 3.5f), "traffic z advances");
}

} // namespace

int main() {
    testTargetCycling();
    testDeterministicManualFlight();
    testRollRotatesLateralFlightAxes();
    testApproachAssistStopsAtWorkingRange();
    testWorldStepsMovingEntities();
}
