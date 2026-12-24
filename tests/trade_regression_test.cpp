#include "game.hpp"

#include <array>
#include <cassert>
#include <charconv>
#include <string>
#include <string_view>

namespace {

using yonder::Action;
using yonder::EntityKind;
using yonder::HudFrame;
using yonder::InputFrame;
using yonder::ModeContext;
using yonder::SceneEntity;
using yonder::WorldState;

[[nodiscard]] std::array<SceneEntity, 4> markets() {
    return {{
        {yonder::kEntityQinghe, "青穗", EntityKind::Station, {-16, 6, -9}, {}, 10, true, true, 0},
        {yonder::kEntityGravel, "砾港", EntityKind::Station, {-60, 48, -342}, {}, 10, true, true, 0},
        {yonder::kEntityEmber, "烬环", EntityKind::Station, {290, -60, -380}, {}, 10, true, true, 0},
        {yonder::kEntityFarLamp, "远灯", EntityKind::Station, {95, 114, 424}, {}, 10, true, true, 0},
    }};
}

void press(ModeContext& context, InputFrame& input, Action action, float dt = 0.0f) {
    input = {};
    input.pressed[static_cast<std::size_t>(action)] = true;
    context.dt = dt;
    yonder::updateTrade(context);
}

[[nodiscard]] int realizedProfit(const HudFrame& hud) {
    for (const auto& row : hud.rows) {
        if (row.key != "财务") continue;
        const auto marker = row.value.find("实利$");
        assert(marker != std::string_view::npos);
        const auto start = marker + std::string_view{"实利$"}.size();
        const auto end = row.value.find('/', start);
        assert(end != std::string_view::npos);
        int result{};
        const auto parse = std::from_chars(row.value.data() + start, row.value.data() + end, result);
        assert(parse.ec == std::errc{} && parse.ptr == row.value.data() + end);
        return result;
    }
    assert(false && "trade financial HUD row missing");
    return 0;
}

[[nodiscard]] std::string_view rowValue(const HudFrame& hud, std::string_view key) {
    for (const auto& row : hud.rows) if (row.key == key) return row.value;
    return {};
}

void samePortRoundTripCannotCreateProfit() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    press(context, input, Action::Option2);

    assert(realizedProfit(hud) <= 0);
    assert(rowValue(hud, "货舱").starts_with("0/6"));
}

void marketSpreadStillRewardsARealRouteAndShowsBayChoice() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    world.ship.position = entities[1].position;
    world.selectedTargetIndex = 1;
    press(context, input, Action::Option2, 10.0f);

    assert(realizedProfit(hud) > 0);
    assert(rowValue(hud, "砾港").find('\t') != std::string_view::npos);
    assert(rowValue(hud, "改装").find("综合扩舱+3 $150") != std::string_view::npos);
    assert(rowValue(hud, "成本").find("粮$") != std::string_view::npos);
    assert(rowValue(hud, "财务").find("现金$") != std::string_view::npos);

    press(context, input, Action::Option3);
    assert(rowValue(hud, "改装").find("矢量喷口+25% $190") != std::string_view::npos);
    assert(world.ship.hullScale > 1.0f);
}

void coldBayIsSelectableAndPricedBeforePurchase() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    press(context, input, Action::Confirm);
    assert(rowValue(hud, "改装").find("冷藏隔舱+3粮 $135") != std::string_view::npos);
    press(context, input, Action::Option3);
    assert(rowValue(hud, "改装").find("矢量喷口+25% $190") != std::string_view::npos);
    assert(rowValue(hud, "财务").find("现金$25") != std::string_view::npos);
}

void coldBayExtraFoodSlotsStillCannotArbitrageTheSamePort() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    world.ship.position = entities[1].position;
    world.selectedTargetIndex = 1;
    press(context, input, Action::Option2, 10.0f);
    const int profitBeforeColdLoop = realizedProfit(hud);
    assert(profitBeforeColdLoop > 0);

    press(context, input, Action::Confirm);
    press(context, input, Action::Option3);
    assert(rowValue(hud, "财务").find("现金$") != std::string_view::npos);
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    input = {};
    context.dt = 10.0f;
    yonder::updateTrade(context);
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    assert(rowValue(hud, "货舱").starts_with("9/9"));

    press(context, input, Action::Option2);
    assert(realizedProfit(hud) <= profitBeforeColdLoop);
}

void undockedAndFullCargoInputsCannotConsumeMoreCredits() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = {5000, 5000, 5000};
    world.selectedTargetIndex = -1;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    press(context, input, Action::Option1);
    press(context, input, Action::Option3);
    assert(rowValue(hud, "货舱").starts_with("0/6"));
    assert(rowValue(hud, "财务").find("现金$160") != std::string_view::npos);

    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    press(context, input, Action::Option1);
    press(context, input, Action::Option1);
    const std::string cashAtCapacity{rowValue(hud, "财务")};
    press(context, input, Action::Option1);
    assert(rowValue(hud, "货舱").starts_with("6/6"));
    assert(rowValue(hud, "财务") == cashAtCapacity);
}

void recentTradeFeedbackRemainsVisibleAfterCompletion() {
    auto entities = markets();
    WorldState world;
    world.entities = entities;
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    InputFrame input;
    HudFrame hud;
    ModeContext context{0.0f, input, world, hud};

    yonder::resetTrade();
    context.dt = 300.0f;
    yonder::updateTrade(context);
    for (int trip = 0; trip < 15; ++trip) {
        world.ship.position = entities[0].position;
        world.selectedTargetIndex = 0;
        press(context, input, Action::Option1, 27.0f);
        world.ship.position = entities[3].position;
        world.selectedTargetIndex = 3;
        press(context, input, Action::Option2, 27.0f);
        if (trip == 3) {
            world.ship.position = entities[0].position;
            world.selectedTargetIndex = 0;
            press(context, input, Action::Option3);
        }
    }

    assert(realizedProfit(hud) >= 600 && hud.progress == 1.0f);
    world.ship.position = entities[3].position;
    world.selectedTargetIndex = 3;
    press(context, input, Action::Option2);
    assert(hud.line2.starts_with("没有") &&
           "post-completion sale errors take precedence over the success reminder");

    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    press(context, input, Action::Option1);
    world.ship.position = entities[3].position;
    world.selectedTargetIndex = 3;
    press(context, input, Action::Option2);
    assert(hud.line2.starts_with("售出") &&
           "post-completion sales show their temporary transaction result");
}

} // namespace

int main() {
    samePortRoundTripCannotCreateProfit();
    marketSpreadStillRewardsARealRouteAndShowsBayChoice();
    coldBayIsSelectableAndPricedBeforePurchase();
    coldBayExtraFoodSlotsStillCannotArbitrageTheSamePort();
    undockedAndFullCargoInputsCannotConsumeMoreCredits();
    recentTradeFeedbackRemainsVisibleAfterCompletion();
}
