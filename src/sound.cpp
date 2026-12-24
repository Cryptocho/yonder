#include "sound.hpp"

#include <cmath>

namespace yonder {

using wyrm::audio::AudioDevice;
using wyrm::audio::Sound;
using std::filesystem::path;

Soundscape::Loop::Loop(AudioDevice& device, const path& file) : stream(device, file) {
    stream.setLooping(true);
    stream.setVolume(0);
    stream.play();
}

void Soundscape::Loop::fade(float target, float rate, float dt) {
    if (gain == target) return;
    gain += (target - gain) * (1 - std::exp(-rate * dt));
    if (std::abs(target - gain) < 0.0001f) gain = target;
    stream.setVolume(gain);
}

Soundscape::Soundscape(AudioDevice& device, const path& directory)
    : device(device), cabin(device, directory / "cabin.wav"), thrust(device, directory / "thrust.wav"),
      brake(device, directory / "brake.wav"), field(device, directory / "field.wav") {
    auto load = [&](Cue cue, const char* name, float gain) {
        clips.emplace(cue, Clip{Sound(device, directory / name), gain});
    };
    load(Cue::Select, "select.wav", .15f);
    load(Cue::Enter, "enter.wav", .31f);
    load(Cue::Lock, "lock.wav", .24f);
    load(Cue::Dock, "dock.wav", .33f);
    load(Cue::Accept, "accept.wav", .29f);
    load(Cue::Reject, "reject.wav", .22f);
    load(Cue::Cargo, "cargo.wav", .23f);
    load(Cue::Pulse, "pulse.wav", .24f);
    load(Cue::Record, "record.wav", .31f);
    load(Cue::Loss, "loss.wav", .34f);
    load(Cue::Return, "return.wav", .32f);
    load(Cue::Zero, "zero.wav", .36f);
    load(Cue::Cross, "cross.wav", .46f);
    load(Cue::Impulse, "impulse.wav", .19f);
    load(Cue::Release, "release.wav", .16f);
}

void Soundscape::setMuted(bool value) {
    muted = value;
    burnTime = 0;
    device.setMasterVolume(muted ? 0 : 1);
    if (muted) device.stopAll();
}

void Soundscape::play(Cue cue, float level, float pitch, float pan) {
    if (muted || cue == Cue::None) return;
    auto& clip = clips.at(cue);
    if (clip.cooldown > 0) return;
    clip.cooldown = cue == Cue::Select ? .07f : .16f;
    static_cast<void>(device.play(clip.sample, {.volume = clip.gain * level, .pitch = pitch, .pan = pan}));
}

void Soundscape::tick(float dt) {
    for (auto& [cue, clip] : clips) clip.cooldown -= dt;
    // Live devices run on their own clock; render() drives a device without output.
    device.update(0);
}

void Soundscape::transition(Mode mode, int menuChoice) {
    device.stopAll();
    for (auto& [cue, clip] : clips) clip.cooldown = 0;
    for (Loop* loop : {&thrust, &brake, &field}) {
        loop->gain = 0;
        loop->stream.setVolume(0);
    }
    choice = menuChoice;
    docked = acquired = selected = -1;
    burnTime = 0;
    if (mode == Mode::Menu) play(Cue::Select, 1, .82f);
    else play(Cue::Enter);
}

void Soundscape::menu(int menuChoice, float dt) {
    tick(dt);
    if (choice != menuChoice) play(Cue::Select, 1, .91f + .06f * menuChoice);
    choice = menuChoice;
    cabin.fade(.12f, 3, dt);
}

void Soundscape::flight(const ModeContext& step) {
    const auto& [dt, input, world, hud, feedback] = step;
    const auto& ship = world.ship;
    tick(dt);
    if (feedback.action == Cue::Cross) {
        device.stopAll();
        play(Cue::Cross);
        burnTime = 0;
        return;
    }
    cabin.fade(world.beyond ? .025f : .19f, 5, dt);
    field.fade(world.beyond ? .14f : feedback.field * .35f, 5, dt);
    thrust.fade(.42f * ship.driveLoad, ship.driveLoad > 0 ? 12 : 6, dt);
    brake.fade(.43f * ship.brakeLoad, 14, dt);
    // Don't vent again for every tiny correction at the end of an assisted approach.
    if (ship.driveLoad > .1f) burnTime += dt;
    else {
        if (burnTime > .22f) play(Cue::Release);
        burnTime = 0;
    }
    if (input.wasPressed(Action::StrafeLeft) || input.wasPressed(Action::StrafeRight) ||
        input.wasPressed(Action::Rise) || input.wasPressed(Action::Descend)) {
        const float side = float(input.isDown(Action::StrafeRight)) - float(input.isDown(Action::StrafeLeft));
        play(Cue::Impulse, 1, 1, .6f * side);
    }
    if (world.beyond) return;

    play(feedback.action);
    if (feedback.event == Cue::Pulse && feedback.dimPulse) play(Cue::Pulse, .62f, .79f);
    else if (feedback.event == Cue::Cargo && feedback.autonomous) play(Cue::Cargo, .65f, .88f, -.38f);
    else play(feedback.event);

    if (feedback.docked >= 0 && feedback.docked != docked) play(Cue::Dock);
    docked = feedback.docked;
    const int target = world.selectedTargetIndex;
    const bool mystery = hud.mode == Mode::Explore || hud.mode == Mode::Anomaly;
    const int contact = mystery && world.targetDistance <= kTargetAcquireRangeUnits ? target : -1;
    if (contact >= 0 && acquired != contact) play(Cue::Lock);
    else if (input.wasPressed(Action::ToggleAssist)) play(Cue::Select, 1, ship.assist ? 1.2f : .8f);
    else if (selected != target && target >= 0 &&
             (input.wasPressed(Action::SelectNext) || input.wasPressed(Action::SelectPrevious) ||
              input.mousePressed)) play(Cue::Select);
    selected = target;
    acquired = contact;
}

} // namespace yonder
