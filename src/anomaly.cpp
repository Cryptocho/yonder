#include "game.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace yonder {
namespace {

constexpr std::uint32_t kRed = 1u << 0;
constexpr std::uint32_t kAmber = 1u << 1;
constexpr std::uint32_t kViolet = 1u << 2;
constexpr std::uint32_t kBluePulse = 1u << 3;
constexpr int kSignalHorizonBits = 2;
constexpr float kUnitsPerBit = 80.0f;
constexpr float kPulsePeriod = 24.0f;
constexpr float kPulseStart = 12.0f;
constexpr float kPulseEnd = 16.0f;
constexpr Vec3 kNearGatePosition{-16.0f, 6.0f, -89.0f};
constexpr Vec3 kBeyondBodyPosition{-14.0f, 8.0f, -48.0f};

struct AnomalyState {
    float clock{};
    float noticeTime{};
    bool nearAmber{true};
    bool nearViolet{};
    bool farKnown{};
    bool carriedViolet{};
    bool pulseWasActive{};
    bool enteredBeyond{};
    std::uint32_t lastFarRecords{kRed | kViolet};
    std::string_view notice{};
    std::array<char, 40> nearDisplay{};
    std::array<char, 40> farDisplay{};
    std::array<char, 40> pulseCountdown{};
    std::array<HudRow, 5> rows{{
        {"门距", "2 bit"},
        {"近端档", "赤·琥珀"},
        {"远端档", "未采样"},
        {"下一变", "蓝脉冲将至"},
        {"舰载", "空"},
    }};
};

AnomalyState state;

Vec3 add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 subtract(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

float length(Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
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

int recordDistance(std::uint32_t a, std::uint32_t b) {
    // These are independent fair one-bit records; an asymmetric record contributes one bit.
    std::uint32_t different = a ^ b;
    int bits = 0;
    while (different != 0) {
        bits += static_cast<int>(different & 1u);
        different >>= 1;
    }
    return bits;
}

void setNotice(std::string_view text, float seconds = 3.0f) {
    state.notice = text;
    state.noticeTime = seconds;
}

void appendRecord(std::array<char, 40>& buffer, std::size_t& used, std::string_view record) {
    if (used != 0) {
        for (char byte : std::string_view{"·"}) {
            if (used + 1 >= buffer.size()) break;
            buffer[used++] = byte;
        }
    }
    for (char byte : record) {
        if (used + 1 >= buffer.size()) break;
        buffer[used++] = byte;
    }
    buffer[used] = '\0';
}

std::string_view formatRecords(std::array<char, 40>& buffer, std::uint32_t mask) {
    buffer.fill('\0');
    std::size_t used = 0;
    if (mask & kRed) appendRecord(buffer, used, "赤");
    if (mask & kAmber) appendRecord(buffer, used, "琥珀");
    if (mask & kViolet) appendRecord(buffer, used, "紫");
    if (mask & kBluePulse) appendRecord(buffer, used, "蓝");
    return buffer.data();
}

void arriveBeyond(WorldState& world, SceneEntity* landmark) {
    world.beyond = true;
    for (auto& entity : world.entities) {
        entity.visible = false;
        entity.selectable = false;
        entity.activity = 0.0f;
        entity.velocity = {};
    }
    if (landmark) {
        landmark->label = "冰镜星";
        landmark->position = kBeyondBodyPosition;
        landmark->radius = 14.0f;
        landmark->visible = true;
        landmark->selectable = true;
        landmark->activity = 1.0f;
        world.selectedTargetIndex = static_cast<int>(landmark - world.entities.data());
    }
    world.ship.position = {};
    world.ship.velocity = {};
    world.ship.yaw = 0.0f;
    world.ship.pitch = 0.0f;
    world.ship.roll = 0.0f;
    world.ship.assist = false;
    state.enteredBeyond = true;
}

void setHud(ModeContext& context, int distance, bool pulseActive, SceneEntity* nearGate,
            SceneEntity* farGate, SceneEntity* beyondBody) {
    auto& hud = context.hud;
    hud.mode = Mode::Anomaly;
    hud.title = "记录与视界";

    if (state.enteredBeyond || context.world.beyond) {
        hud.line1 = "越过折界：冰镜星悬在陌生日蚀上方。";
        hud.line2 = "航路已成；继续自由飞行与观测。";
        hud.rows = {};
        hud.progress = 1.0f;
        hud.hints = {};
        if (beyondBody) {
            beyondBody->label = "冰镜星";
            beyondBody->position = kBeyondBodyPosition;
            beyondBody->radius = 14.0f;
            beyondBody->visible = true;
            beyondBody->selectable = true;
            beyondBody->activity = 1.0f;
        }
        return;
    }

    static constexpr std::array<std::string_view, 2> hints{
        "X 采样 / Enter 穿行", "1赤 2琥珀 3紫"};
    hud.hints = hints;

    state.rows[0] = {"门距", distance > kSignalHorizonBits ? ">2 bit·失联" :
                              distance == 0 ? "0 bit" : distance == 1 ? "1 bit" : "2 bit"};
    formatRecords(state.nearDisplay, kRed | (state.nearAmber ? kAmber : 0u) |
                                      (state.nearViolet ? kViolet : 0u));
    state.rows[1] = {"近端档", state.nearDisplay.data()};
    if (!state.farKnown) {
        state.rows[2] = {"远端档", "未采样"};
    } else if (distance > kSignalHorizonBits) {
        formatRecords(state.farDisplay, state.lastFarRecords);
        state.rows[2] = {"远端旧档", state.farDisplay.data()};
    } else {
        std::uint32_t currentFar = kRed | kViolet | (pulseActive ? kBluePulse : 0u);
        state.lastFarRecords = currentFar;
        formatRecords(state.farDisplay, currentFar);
        state.rows[2] = {"远端档", state.farDisplay.data()};
    }
    const float phase = std::fmod(state.clock, kPulsePeriod);
    const float untilChange = pulseActive ? kPulseEnd - phase :
        phase < kPulseStart ? kPulseStart - phase : kPulsePeriod - phase + kPulseStart;
    std::snprintf(state.pulseCountdown.data(), state.pulseCountdown.size(), "%s%.0fs",
                  pulseActive ? "擦除 " : "蓝记 ", std::ceil(untilChange));
    state.rows[3] = {"下一变", state.pulseCountdown.data()};
    state.rows[4] = {"舰载", state.carriedViolet ? "紫" : "空"};
    hud.rows = state.rows;
    hud.progress = -1.0f;

    if (state.noticeTime > 0.0f) {
        hud.line1 = state.notice;
        hud.line2 = distance == 0 ? "两门已重合；近门30u内按 Enter 穿行。"
            : distance > kSignalHorizonBits ? "远端失联；可等私记擦除，近门操作仍有效。"
            : "1/2/3只在近门24u内改写；改后观察门距。";
    } else if (distance > kSignalHorizonBits) {
        hud.line1 = "回波失联：门距已越过2bit信号视界。";
        hud.line2 = "远端新档不可知；等待周期擦除或改写近端。";
    } else if (distance == 0) {
        hud.line1 = "两端记录相同，彼此可还原；信息距为0。";
        hud.line2 = "只显示一处重合门；近门30u内按 Enter。";
    } else if (state.farKnown) {
        hud.line1 = "两端记录已知；只有一端独有的位会拉开门距。";
        hud.line2 = "1/2/3近门24u内改写；Enter穿行需30u内。";
    } else {
        hud.line1 = "近端档已读；远端回波在2bit视界内。";
        hud.line2 = "X采样≤24u；门距归零后Enter≤30u穿行。";
    }

    if (nearGate) {
        nearGate->label = state.nearAmber || state.nearViolet ? "近侧折界·有私记" : "近侧折界";
        nearGate->visible = true;
        nearGate->selectable = true;
        nearGate->activity = distance == 0 ? 1.0f : 0.35f + (pulseActive ? 0.2f : 0.0f);
    }
    if (farGate) {
        farGate->label = "远侧折界";
        farGate->visible = distance != 0 && distance <= kSignalHorizonBits;
        farGate->selectable = farGate->visible;
        farGate->activity = pulseActive ? 0.9f : 0.45f;
    }
}

} // namespace

void resetAnomaly() {
    state = {};
    state.nearAmber = true;
    state.rows = {{{"门距", "2 bit"}, {"近端档", "赤·琥珀"},
                   {"远端档", "未采样"}, {"下一变", "蓝记将至"},
                   {"舰载", "空"}}};
}

void updateAnomaly(ModeContext& context) {
    auto& world = context.world;
    SceneEntity* nearGate = findEntity(world, kEntityAnomalyGate0);
    SceneEntity* farGate = findEntity(world, kEntityAnomalyGate1);
    SceneEntity* beyondBody = findEntity(world, kEntitySignal0);
    SceneEntity* oldSignal = findEntity(world, kEntitySignal1);
    if (world.beyond) {
        setHud(context, 0, false, nearGate, farGate, beyondBody);
        return;
    }
    if (!nearGate || !farGate) {
        context.hud.mode = Mode::Anomaly;
        context.hud.title = "记录与视界";
        context.hud.line1 = "折界传感器尚未就绪。";
        context.hud.line2 = "Backspace 返回后重开。";
        context.hud.progress = 0.0f;
        return;
    }

    if (beyondBody) {
        beyondBody->visible = false;
        beyondBody->selectable = false;
        beyondBody->activity = 0.0f;
    }
    if (oldSignal) {
        oldSignal->visible = false;
        oldSignal->selectable = false;
        oldSignal->activity = 0.0f;
    }
    nearGate->position = kNearGatePosition;
    nearGate->radius = 8.0f;
    nearGate->visible = true;
    nearGate->selectable = true;

    state.clock += context.dt;
    state.noticeTime = std::max(0.0f, state.noticeTime - context.dt);
    const float phase = std::fmod(state.clock, kPulsePeriod);
    const bool pulseActive = phase >= kPulseStart && phase < kPulseEnd;
    std::uint32_t nearRecords = kRed | (state.nearAmber ? kAmber : 0u) |
                                (state.nearViolet ? kViolet : 0u);
    std::uint32_t farRecords = kRed | kViolet | (pulseActive ? kBluePulse : 0u);
    int distance = recordDistance(nearRecords, farRecords);
    const bool pulseChanged = pulseActive != state.pulseWasActive;
    if (pulseChanged) {
        if (pulseActive) {
            setNotice("远端脉冲到达：私位改变门距。", 3.5f);
        } else {
            setNotice("远端脉冲擦除：回波按当前门距恢复。", 3.5f);
        }
    }
    state.pulseWasActive = pulseActive;

    farGate->position = add(nearGate->position, {0.0f, 0.0f, -distance * kUnitsPerBit});
    farGate->visible = distance != 0 && distance <= kSignalHorizonBits;
    farGate->selectable = farGate->visible;
    farGate->radius = 8.0f;

    const InputFrame& input = context.input;
    SceneEntity* selected = selectedEntity(world);
    if (input.wasPressed(Action::Scan) && selected) {
        if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
            setNotice("采样太远：X 需在24u内。");
        } else if (selected->id == kEntityAnomalyGate1) {
            if (distance > kSignalHorizonBits) {
                setNotice("远门越过视界；等回波重现再采样。");
            } else {
                state.farKnown = true;
                state.carriedViolet = true;
                state.lastFarRecords = farRecords;
                setNotice("远端记录已采；紫记可由舰载带回。", 3.5f);
            }
        } else if (selected->id == kEntityAnomalyGate0) {
            setNotice("近端档已读取；对照远端独有位。", 3.0f);
        }
    }

    selected = selectedEntity(world);
    if (selected && selected->id == kEntityAnomalyGate0) {
        const bool closeEnough = inRange(world, *nearGate, kTargetAcquireRangeUnits);
        if (input.wasPressed(Action::Option1)) {
            if (!closeEnough) {
                setNotice("重放需在近门24u内。");
            } else {
                setNotice("赤记本来两端共有；重复后距离不变。");
            }
        }
        if (input.wasPressed(Action::Option2)) {
            if (!closeEnough) {
                setNotice("改写需在近门24u内。");
            } else {
                state.nearAmber = !state.nearAmber;
                setNotice(state.nearAmber
                    ? "琥珀只在近端持有；写回后门距增加1bit。"
                    : "琥珀只在近端持有；擦除后门距减少1bit。");
            }
        }
        if (input.wasPressed(Action::Option3)) {
            if (!closeEnough) {
                setNotice("改写需在近门24u内。");
            } else if (!state.carriedViolet) {
                setNotice("未载紫记；远端可达时先近距采样。");
            } else {
                state.nearViolet = !state.nearViolet;
                setNotice(state.nearViolet
                    ? "紫记已重放到近端；它不再是单端私记。"
                    : "紫记从近端撤回；它重新成为远端私记。");
            }
        }
    }

    nearRecords = kRed | (state.nearAmber ? kAmber : 0u) |
                  (state.nearViolet ? kViolet : 0u);
    farRecords = kRed | kViolet | (pulseActive ? kBluePulse : 0u);
    distance = recordDistance(nearRecords, farRecords);
    farGate->position = add(nearGate->position, {0.0f, 0.0f, -distance * kUnitsPerBit});
    farGate->visible = distance != 0 && distance <= kSignalHorizonBits;
    farGate->selectable = farGate->visible;

    selected = selectedEntity(world);
    if (input.wasPressed(Action::Interact) && selected &&
        (selected->id == kEntityAnomalyGate0 || selected->id == kEntityAnomalyGate1)) {
        if (!inRange(world, *selected, kDockingRangeUnits)) {
            setNotice("穿行需在门前30u内。");
        } else if (distance != 0) {
            setNotice("门距尚未归零；通行还未成立。", 3.0f);
        } else {
            arriveBeyond(world, beyondBody);
        }
    }

    setHud(context, distance, pulseActive, nearGate, farGate, beyondBody);
}

} // namespace yonder
