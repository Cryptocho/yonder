#include "sound.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace {
using namespace yonder;
constexpr float dt = 1.0f / 60;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void flightLoads() {
    WorldState world;
    InputFrame input;
    input.down[static_cast<int>(Action::Forward)] = true;
    for (int i = 0; i < 60; ++i) advanceFlight(world, input, dt);
    expect(world.ship.driveLoad > 0, "manual thrust");
    advanceFlight(world, {}, dt);
    expect(world.ship.driveLoad == 0 && world.ship.brakeLoad == 0, "coasting has no engine load");
    input = {};
    input.down[static_cast<int>(Action::Brake)] = true;
    advanceFlight(world, input, dt);
    expect(world.ship.brakeLoad > 0, "active braking");

    std::array<SceneEntity, 1> targets{{{kEntityGravel, "砾港", EntityKind::Station, {0, 0, -280}}}};
    world.entities = targets;
    world.selectedTargetIndex = 0;
    world.ship.assist = true;
    bool drove = false, braked = false;
    for (int i = 0; i < 600; ++i) {
        advanceFlight(world, {}, dt);
        drove |= world.ship.driveLoad > 0;
        braked |= world.ship.brakeLoad > 0;
        if (i > 480) expect(world.ship.driveLoad == 0 && world.ship.brakeLoad == 0, "assist at rest");
    }
    expect(drove && braked, "assist accelerates and brakes");
}

void modeEdges() {
    std::array<SceneEntity, 5> entities{{
        {kEntityQinghe, "青穗", EntityKind::Station, {-16, 6, -9}},
        {kEntityGravel, "砾港", EntityKind::Station, {-60, 48, -342}},
        {kEntitySignal0, "镜体", EntityKind::Signal},
        {kEntityAnomalyGate0, "近门", EntityKind::Anomaly},
        {kEntityAnomalyGate1, "远门", EntityKind::Anomaly}
    }};
    InputFrame input;
    WorldState world;
    world.entities = entities;
    HudFrame hud;
    ModeContext step{dt, input, world, hud};
    resetExplore();
    world.selectedTargetIndex = 2;
    bool bright = false;
    for (int i = 0; i < 180; ++i) {
        updateExplore(step);
        const bool now = entities[2].activity > .5f;
        expect((step.feedback.event == Cue::Pulse) == (bright != now), "one pulse per visible edge");
        if (now != bright) expect(step.feedback.dimPulse == !now, "pulse polarity");
        bright = now;
    }
    resetAnomaly();
    world.selectedTargetIndex = 3;
    step.dt = 12;
    updateAnomaly(step);
    expect(step.feedback.event == Cue::Loss && !entities[4].visible, "horizon loss");
    step.dt = 4;
    updateAnomaly(step);
    expect(step.feedback.event == Cue::Return && entities[4].visible, "horizon recovery");
    updateAnomaly(step);
    expect(step.feedback.event == Cue::None, "recovery is not repeated");

    resetTrade();
    world.selectedTargetIndex = 0;
    input.pressed[static_cast<int>(Action::Option2)] = true;
    updateTrade(step);
    expect(step.feedback.action == Cue::Reject, "empty sale rejected");
    input = {};
    input.pressed[static_cast<int>(Action::Option1)] = true;
    updateTrade(step);
    expect(step.feedback.action == Cue::Accept, "purchase accepted");
}

void headlessMix() {
    wyrm::audio::AudioDevice device({.headless = true});
    Soundscape sound(device, YONDER_AUDIO_DIR);
    std::array<float, 1600> samples;
    auto audible = [&] {
        device.render(samples);
        return std::any_of(samples.begin(), samples.end(), [](float v) { return std::abs(v) > 1e-5f; });
    };
    sound.transition(Mode::Explore, 0);
    bool played = false;
    for (int i = 0; i < 15; ++i) played |= audible();
    expect(played, "mode entry plays on a device without speakers");
    sound.setMuted(true);
    sound.transition(Mode::Trade, 1);
    sound.menu(2, dt);
    expect(!audible(), "muting silences loops and one-shots immediately across transitions");
    sound.setMuted(false);
    sound.menu(2, dt);
    expect(audible(), "cabin loop resumes");
}
} // namespace

int main() {
    flightLoads();
    modeEdges();
    headlessMix();
}
