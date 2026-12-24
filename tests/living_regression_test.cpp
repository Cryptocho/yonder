#include "game.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <string_view>

namespace {

using namespace yonder;

std::array<SceneEntity, 4> stations() {
    return {{
        {kEntityQinghe, "青穗", EntityKind::Station, {-16, 6, -9}, {}, 10, true, true, 0},
        {kEntityGravel, "砾港", EntityKind::Station, {-60, 48, -342}, {}, 10, true, true, 0},
        {kEntityEmber, "烬环", EntityKind::Station, {290, -60, -380}, {}, 10, true, true, 0},
        {kEntityFarLamp, "远灯", EntityKind::Station, {95, 114, 424}, {}, 10, true, true, 0},
    }};
}

void step(WorldState& world, HudFrame& hud, float dt = 0.0f, Action action = Action::Count) {
    InputFrame input{};
    if (action != Action::Count) input.pressed[static_cast<std::size_t>(action)] = true;
    ModeContext context{dt, input, world, hud};
    updateLiving(context);
}

int comparisonSnapshots(const HudFrame& hud) {
    int count = 0;
    for (const auto& row : hud.rows) {
        if (row.key == "记录" && row.value.find("/基线") != std::string_view::npos) ++count;
    }
    return count;
}

void relinkKeepsSnapshotSeparateFromCurrentRouteFeedback() {
    auto entities = stations();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    HudFrame hud{};
    resetLiving();

    step(world, hud, 120.0f);
    assert(comparisonSnapshots(hud) == 1);
    assert(hud.line2.find("120秒砾港") == std::string_view::npos);

    step(world, hud, 0.0f, Action::Option3);
    step(world, hud, 0.0f, Action::Interact);
    world.ship.position = entities[1].position;
    step(world, hud, 0.0f, Action::Interact);
    assert(hud.line2.find("航路已开") != std::string_view::npos);
    assert(comparisonSnapshots(hud) == 1);
    step(world, hud, 8.0f);
    assert(hud.line2.starts_with("知路1趟"));

    world.ship.position = entities[1].position;
    step(world, hud, 0.0f, Action::Option2);
    step(world, hud, 0.0f, Action::Interact);
    world.ship.position = entities[3].position;
    step(world, hud, 0.0f, Action::Interact);
    assert(hud.line2.find("航路已开") != std::string_view::npos);
    step(world, hud, 8.0f);
    assert(hud.line2.starts_with("矿路1趟"));
}

} // namespace

int main() {
    relinkKeepsSnapshotSeparateFromCurrentRouteFeedback();
}
