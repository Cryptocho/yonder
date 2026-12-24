#include "game.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace yonder {
namespace {

struct StationReading {
    std::string_view id;
    std::string_view display;
    int codeIndex;
};

constexpr std::array<StationReading, 4> stations{{
    {kEntityQinghe, "青穗·周期01", 0},
    {kEntityGravel, "砾港·周期10", 1},
    {kEntityEmber, "烬环·周期11", 2},
    {kEntityFarLamp, "远灯·周期01", 0},
}};

struct ExploreState {
    std::uint8_t sampled{};
    std::array<int, 3> firstForCode{{-1, -1, -1}};
    int pairA{-1};
    int pairB{-1};
    bool bodyScanned{};
    bool complete{};
    Vec3 midpoint{};
    Vec3 axis{0.0f, 0.0f, 1.0f};
    std::string_view lastReading{"—"};
    std::string_view pairLabel{"—"};
    std::array<HudRow, 2> rows{{
        {"采样", "0 / 4"},
        {"最近", "—"},
    }};
};

ExploreState state;

float length(Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 subtract(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 scale(Vec3 v, float amount) {
    return {v.x * amount, v.y * amount, v.z * amount};
}

SceneEntity* findEntity(WorldState& world, std::string_view id) {
    for (auto& entity : world.entities) {
        if (entity.id == id) return &entity;
    }
    return nullptr;
}

SceneEntity* selectedEntity(WorldState& world) {
    const int index = world.selectedTargetIndex;
    if (index < 0 || index >= static_cast<int>(world.entities.size())) return nullptr;
    auto& entity = world.entities[static_cast<std::size_t>(index)];
    return entity.visible && entity.selectable ? &entity : nullptr;
}

bool inRange(const WorldState& world, const SceneEntity& entity, float range) {
    return length(subtract(entity.position, world.ship.position)) <= range;
}

int stationIndex(std::string_view id) {
    for (int i = 0; i < static_cast<int>(stations.size()); ++i) {
        if (stations[static_cast<std::size_t>(i)].id == id) return i;
    }
    return -1;
}

void revealBody(WorldState& world, int first, int second) {
    state.pairA = first;
    state.pairB = second;
    const auto* qinghe = findEntity(world, kEntityQinghe);
    const auto* farLamp = findEntity(world, kEntityFarLamp);
    if (qinghe && farLamp) {
        state.midpoint = scale(add(qinghe->position, farLamp->position), 0.5f);
        Vec3 baseline = subtract(farLamp->position, qinghe->position);
        const float baselineLength = length(baseline);
        if (baselineLength > 0.001f) state.axis = scale(baseline, 1.0f / baselineLength);
    }
    state.pairLabel = "青穗 × 远灯";
}

void setHud(ModeContext& context, SceneEntity* signal0, SceneEntity* signal1) {
    auto& hud = context.hud;
    hud.mode = Mode::Explore;
    hud.title = "信号与预报";
    hud.hints = {};
    hud.progress = 0.08f + 0.12f * static_cast<float>(std::popcount(state.sampled));

    const int count = std::popcount(state.sampled);
    state.rows[0].value = count == 0 ? "0 / 4" : count == 1 ? "1 / 4" : count == 2 ? "2 / 4" :
                          count == 3 ? "3 / 4" : "4 / 4";
    state.rows[1].value = state.lastReading;
    hud.rows = state.rows;

    static constexpr std::array<std::string_view, 1> sampleHint{"X 采样"};
    static constexpr std::array<std::string_view, 1> bodyHint{"X 识别"};
    static constexpr std::array<std::string_view, 1> routeHint{"Enter 穿航口"};

    if (state.complete) {
        hud.title = "远方已入图";
        hud.line1 = "预报成真：镜脊外，回声仍向远处延伸。";
        hud.line2 = "发现已记入航图；Backspace 可重新追迹。";
        hud.progress = 1.0f;
        hud.hints = routeHint;
        if (signal1) signal1->label = "镜脊·已记录";
        return;
    }

    if (state.bodyScanned) {
        hud.title = "预测兑现";
        hud.line1 = "镜体回声沿基线越过远灯，航口已显。";
        hud.line2 = "亲自飞到镜脊；Enter 穿过它。";
        hud.progress = 0.78f;
        hud.hints = routeHint;
        if (signal0) signal0->activity = 0.9f;
        if (signal1) signal1->activity = 1.0f;
        return;
    }

    if (state.pairA >= 0) {
        hud.title = "同拍回声";
        hud.line1 = "青穗与远灯周期码同为01。";
        hud.line2 = "下一拍可预报；测向回声指向基线中点。";
        hud.progress = 0.52f;
        hud.hints = bodyHint;
        if (signal0) {
            signal0->label = "折光体";
            signal0->visible = true;
            signal0->selectable = true;
            signal0->position = state.midpoint;
            signal0->activity = 0.75f;
        }
        if (signal1) {
            signal1->visible = false;
            signal1->selectable = false;
        }
        state.rows[1].value = state.pairLabel;
        hud.rows = state.rows;
        return;
    }

    if (count == 0) {
        hud.line1 = "陌生天体的回波，藏着可预测的下一拍。";
        hud.line2 = "X 采样任意台站；比较相同节律，不必全访。";
    } else {
        hud.line1 = "样本已留：相同码才共享一段过去。";
        hud.line2 = "再采一站；若节律不同，换个方向追踪。";
    }
    hud.hints = sampleHint;
}

} // namespace

void resetExplore() {
    state = {};
    state.firstForCode = {{-1, -1, -1}};
    state.axis = {0.0f, 0.0f, 1.0f};
    state.lastReading = "—";
    state.pairLabel = "—";
}

void updateExplore(ModeContext& context) {
    auto& world = context.world;
    SceneEntity* signal0 = findEntity(world, kEntitySignal0);
    SceneEntity* signal1 = findEntity(world, kEntitySignal1);

    if (signal0 && state.pairA < 0) {
        signal0->visible = false;
        signal0->selectable = false;
        signal0->activity = 0.0f;
    }
    if (signal1 && !state.bodyScanned) {
        signal1->visible = false;
        signal1->selectable = false;
        signal1->activity = 0.0f;
    }

    if (signal1 && state.bodyScanned) {
        signal1->label = "镜脊航口";
        signal1->visible = true;
        signal1->selectable = true;
        signal1->position = add(state.midpoint, scale(state.axis, 320.0f));
        signal1->activity = state.complete ? 1.0f : 0.8f;
    }

    const InputFrame& input = context.input;
    SceneEntity* selected = selectedEntity(world);
    if (input.wasPressed(Action::Scan) && selected) {
        const int index = stationIndex(selected->id);
        if (index >= 0) {
            if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
                state.lastReading = "太远";
            } else if (state.sampled & (1u << index)) {
                state.lastReading = "已留样";
            } else {
                state.sampled |= static_cast<std::uint8_t>(1u << index);
                const auto& reading = stations[static_cast<std::size_t>(index)];
                state.lastReading = reading.display;
                const int previous = state.firstForCode[static_cast<std::size_t>(reading.codeIndex)];
                if (previous >= 0) {
                    revealBody(world, previous, index);
                    if (signal0) {
                        signal0->visible = true;
                        signal0->selectable = true;
                        signal0->label = "折光体";
                        signal0->position = state.midpoint;
                    }
                } else {
                    state.firstForCode[static_cast<std::size_t>(reading.codeIndex)] = index;
                }
            }
        } else if (selected->id == kEntitySignal0 && state.pairA >= 0) {
            if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
                state.lastReading = "镜体太远";
            } else {
                state.bodyScanned = true;
                if (signal1) {
                    signal1->visible = true;
                    signal1->selectable = true;
                    signal1->label = "镜脊航口";
                    signal1->position = add(state.midpoint, scale(state.axis, 320.0f));
                    signal1->activity = 0.8f;
                }
                state.lastReading = "预报兑现";
            }
        }
    }

    selected = selectedEntity(world);
    if (input.wasPressed(Action::Interact) && selected && signal1 &&
        selected->id == kEntitySignal1 && state.bodyScanned) {
        if (inRange(world, *signal1, kDockingRangeUnits)) {
            state.complete = true;
            world.ship.position = add(signal1->position, scale(state.axis, 100.0f));
            world.ship.velocity = {};
        } else {
            state.lastReading = "航口太远";
        }
    }

    if (signal0 && state.pairA >= 0) {
        signal0->label = "折光体";
        signal0->visible = true;
        signal0->selectable = true;
        signal0->position = state.midpoint;
        signal0->activity = state.bodyScanned ? 0.9f : 0.65f;
    }
    if (signal1 && state.bodyScanned) {
        signal1->visible = true;
        signal1->selectable = true;
        signal1->label = state.complete ? "镜脊·已记录" : "镜脊航口";
        signal1->position = add(state.midpoint, scale(state.axis, 320.0f));
        signal1->activity = state.complete ? 1.0f : 0.8f;
    }

    setHud(context, signal0, signal1);
}

} // namespace yonder
