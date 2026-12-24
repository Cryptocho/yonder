#include "game.hpp"

#include <algorithm>
#include <cmath>

namespace yonder {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRotationRate = 1.65f;
constexpr float kRollRate = 1.8f;
constexpr float kMaxSpeed = 160.0f;
constexpr float kAcceleration = 32.0f;
constexpr float kAssistAcceleration = 48.0f;
constexpr float kAssistSpeed = 90.0f;
constexpr float kAssistStopMargin = 1.0f;

[[nodiscard]] Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Vec3 mul(Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
[[nodiscard]] float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] float length(Vec3 v) { return std::sqrt(dot(v, v)); }

[[nodiscard]] Vec3 clampLength(Vec3 v, float maximum) {
    const float magnitude = length(v);
    return magnitude > maximum && magnitude > 0.0f ? mul(v, maximum / magnitude) : v;
}

[[nodiscard]] Vec3 normalized(Vec3 v) {
    const float magnitude = length(v);
    return magnitude > 1.0e-6f ? mul(v, 1.0f / magnitude) : Vec3{};
}

[[nodiscard]] float wrapAngle(float angle) {
    return std::remainder(angle, 2.0f * kPi);
}

[[nodiscard]] float approachAngle(float current, float target, float amount) {
    return current + std::clamp(wrapAngle(target - current), -amount, amount);
}

[[nodiscard]] bool validTarget(const WorldState& world, int index) {
    return index >= 0 && static_cast<std::size_t>(index) < world.entities.size() &&
           world.entities[static_cast<std::size_t>(index)].visible &&
           world.entities[static_cast<std::size_t>(index)].selectable;
}

} // namespace

void refreshTargetDistance(WorldState& world) {
    if (!validTarget(world, world.selectedTargetIndex)) {
        world.selectedTargetIndex = -1;
        world.targetDistance = std::numeric_limits<float>::infinity();
        return;
    }
    world.targetDistance = length(sub(
        world.entities[static_cast<std::size_t>(world.selectedTargetIndex)].position,
        world.ship.position));
}

bool cycleTarget(WorldState& world, int direction) {
    const std::size_t count = world.entities.size();
    if (count == 0 || direction == 0) {
        world.selectedTargetIndex = -1;
        world.targetDistance = std::numeric_limits<float>::infinity();
        return false;
    }

    const int stepDirection = direction > 0 ? 1 : -1;
    const int start = validTarget(world, world.selectedTargetIndex)
        ? world.selectedTargetIndex
        : (stepDirection > 0 ? -1 : 0);
    for (std::size_t step = 1; step <= count; ++step) {
        const int n = static_cast<int>(count);
        const int raw = start + stepDirection * static_cast<int>(step);
        const int candidate = ((raw % n) + n) % n;
        if (validTarget(world, candidate)) {
            world.selectedTargetIndex = candidate;
            refreshTargetDistance(world);
            return true;
        }
    }

    world.selectedTargetIndex = -1;
    world.targetDistance = std::numeric_limits<float>::infinity();
    return false;
}

void advanceFlight(WorldState& world, const InputFrame& input, float dt) {
    if (dt <= 0.0f) return;
    auto& ship = world.ship;
    ship.driveLoad = ship.brakeLoad = 0;

    if (input.wasPressed(Action::ToggleAssist)) ship.assist = !ship.assist;

    const float yawAxis = float(input.isDown(Action::YawRight)) -
                          float(input.isDown(Action::YawLeft));
    const float pitchAxis = float(input.isDown(Action::PitchUp)) -
                            float(input.isDown(Action::PitchDown));
    const float rollAxis = float(input.isDown(Action::RollRight)) -
                           float(input.isDown(Action::RollLeft));
    const bool manualTranslation = input.isDown(Action::Forward) ||
                                   input.isDown(Action::Reverse) ||
                                   input.isDown(Action::StrafeLeft) ||
                                   input.isDown(Action::StrafeRight) ||
                                   input.isDown(Action::Rise) ||
                                   input.isDown(Action::Descend);
    if (ship.assist && (std::abs(yawAxis) + std::abs(pitchAxis) + std::abs(rollAxis) > 0.0f ||
                        manualTranslation)) {
        ship.assist = false;
    }

    ship.yaw = wrapAngle(ship.yaw + yawAxis * kRotationRate * dt);
    ship.pitch = std::clamp(ship.pitch + pitchAxis * kRotationRate * dt, -1.35f, 1.35f);
    ship.roll = wrapAngle(ship.roll + rollAxis * kRollRate * dt);

    const Vec3 forward{std::sin(ship.yaw) * std::cos(ship.pitch),
                       std::sin(ship.pitch),
                       -std::cos(ship.yaw) * std::cos(ship.pitch)};
    const Vec3 right0{std::cos(ship.yaw), 0.0f, std::sin(ship.yaw)};
    const Vec3 up0{-std::sin(ship.yaw) * std::sin(ship.pitch),
                   std::cos(ship.pitch),
                   std::cos(ship.yaw) * std::sin(ship.pitch)};
    const float cosRoll = std::cos(ship.roll);
    const float sinRoll = std::sin(ship.roll);
    const Vec3 right = sub(mul(right0, cosRoll), mul(up0, sinRoll));
    const Vec3 up = add(mul(right0, sinRoll), mul(up0, cosRoll));

    if (ship.assist && validTarget(world, world.selectedTargetIndex)) {
        const Vec3 target = world.entities[static_cast<std::size_t>(world.selectedTargetIndex)].position;
        const Vec3 toTarget = sub(target, ship.position);
        const float distance = length(toTarget);
        const Vec3 direction = normalized(toTarget);
        const Vec3 stopPoint = sub(target, mul(direction, kTargetAcquireRangeUnits - kAssistStopMargin));
        const Vec3 error = sub(stopPoint, ship.position);
        const float desiredSpeed = std::min(
            kAssistSpeed, std::sqrt(2.0f * kAssistAcceleration * length(error)));
        const Vec3 desiredVelocity = mul(normalized(error), desiredSpeed);
        const Vec3 deltaVelocity = clampLength(sub(desiredVelocity, ship.velocity),
                                               kAssistAcceleration * dt);
        // Ignore the small corrections as assist settles onto its stand-off point.
        if (length(error) > 0.15f || length(ship.velocity) > 1.0f) {
            const float load = length(deltaVelocity) / (kAssistAcceleration * dt);
            if (dot(deltaVelocity, ship.velocity) < 0) ship.brakeLoad = load;
            else ship.driveLoad = load;
        }
        ship.velocity = add(ship.velocity, deltaVelocity);

        if (distance > 1.0e-5f) {
            const float desiredYaw = std::atan2(direction.x, -direction.z);
            const float desiredPitch = std::asin(std::clamp(direction.y, -1.0f, 1.0f));
            ship.yaw = approachAngle(ship.yaw, desiredYaw, 2.4f * dt);
            ship.pitch = std::clamp(approachAngle(ship.pitch, desiredPitch, 2.0f * dt),
                                    -1.35f, 1.35f);
        }
    } else if (ship.assist) {
        ship.assist = false;
    } else {
        const float thrust = std::clamp(ship.thrustMultiplier, 0.25f, 3.0f);
        Vec3 acceleration{};
        acceleration = add(acceleration, mul(forward,
            (float(input.isDown(Action::Forward)) - float(input.isDown(Action::Reverse))) *
            kAcceleration * thrust));
        acceleration = add(acceleration, mul(right,
            (float(input.isDown(Action::StrafeRight)) - float(input.isDown(Action::StrafeLeft))) *
            kAcceleration * thrust));
        acceleration = add(acceleration, mul(up,
            (float(input.isDown(Action::Rise)) - float(input.isDown(Action::Descend))) *
            kAcceleration * thrust));
        ship.driveLoad = std::min(length(acceleration) / kAcceleration, 1.25f);
        ship.velocity = add(ship.velocity, mul(acceleration, dt));
        ship.velocity = mul(ship.velocity, std::exp(-0.08f * dt));
    }

    if (input.isDown(Action::Brake)) {
        ship.brakeLoad = std::max(ship.brakeLoad, std::min(length(ship.velocity) / 10.0f, 1.0f));
        ship.velocity = mul(ship.velocity, std::exp(-6.0f * dt));
    }
    ship.velocity = clampLength(ship.velocity, kMaxSpeed);
    ship.position = add(ship.position, mul(ship.velocity, dt));
    refreshTargetDistance(world);
}

void advanceWorld(WorldState& world, float dt) {
    if (dt <= 0.0f) return;
    world.simulationTime += dt;
    for (auto& entity : world.entities) {
        entity.position = add(entity.position, mul(entity.velocity, dt));
        entity.activity = std::clamp(entity.activity, 0.0f, 1.0f);
    }
}

} // namespace yonder
