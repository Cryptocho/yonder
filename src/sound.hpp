#pragma once

#include "game.hpp"

#include <wyrm/audio.hpp>

#include <map>

namespace yonder {

class Soundscape {
public:
    Soundscape(wyrm::audio::AudioDevice& device, const std::filesystem::path& directory);
    void setMuted(bool muted);
    void transition(Mode mode, int menuChoice);
    void menu(int choice, float dt);
    void flight(const ModeContext& step);

private:
    struct Loop {
        wyrm::audio::Music stream; // Wyrm's looping file handle; these are all Foley.
        float gain{};
        Loop(wyrm::audio::AudioDevice& device, const std::filesystem::path& file);
        void fade(float target, float rate, float dt);
    };
    struct Clip {
        wyrm::audio::Sound sample;
        float gain;
        float cooldown{};
    };
    wyrm::audio::AudioDevice& device;
    Loop cabin, thrust, brake, field;
    std::map<Cue, Clip> clips;
    bool muted{};
    int choice{};
    int docked{-1};
    int acquired{-1};
    int selected{-1};
    float burnTime{};
    void tick(float dt);
    void play(Cue cue, float level = 1, float pitch = 1, float pan = 0);
};

} // namespace yonder
