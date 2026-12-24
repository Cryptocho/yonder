#include "game.hpp"
#include "signal_common.hpp"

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

struct AnomalyState {
    float clock{};
    float noticeTime{};
    bool firstUpdate{true};
    bool nearAmber{true};
    bool nearViolet{};
    bool farKnown{};
    bool carriedViolet{};
    bool pulseWasActive{};
    int previousDistance{2};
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

void setHud(ModeContext& context, int distance, bool pulseActive, SceneEntity* nearGate,
            SceneEntity* farGate, SceneEntity* beyondBody) {
    auto& hud = context.hud;
    hud.mode = Mode::Anomaly;
    hud.title = "记录与视界";

    if (state.enteredBeyond || context.world.beyond) {
        signal::placeBeyondLandmark(beyondBody);
        signal::setBeyondHud(hud, Mode::Anomaly);
        return;
    }

    static constexpr std::array<std::string_view, 3> hints{
        "G 辅助接近", "X 采样", "1赤 2琥珀 3紫"};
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
        hud.line1 = "选远侧折界；G辅助接近，X采样。";
        hud.line2 = "X需≤24u；归零后Enter需≤30u。";
    }

    const std::uint32_t nearRecords = kRed | (state.nearAmber ? kAmber : 0u) |
                                      (state.nearViolet ? kViolet : 0u);
    const std::uint32_t farRecords = kRed | kViolet | (pulseActive ? kBluePulse : 0u);
    const std::uint32_t nearPrivate = nearRecords & ~farRecords;
    const std::uint32_t farPrivate = farRecords & ~nearRecords;
    if (nearGate) {
        nearGate->label = (nearPrivate & kAmber) != 0 ? "近侧私记·琥珀"
            : distance == 0 ? "合并门·共持" : "近侧折界";
        nearGate->visible = true;
        nearGate->selectable = true;
        nearGate->activity = distance == 0 ? 1.0f : 0.35f + (pulseActive ? 0.2f : 0.0f);
    }
    if (farGate) {
        farGate->label = state.farKnown && distance <= kSignalHorizonBits &&
                         (farPrivate & kViolet) && (farPrivate & kBluePulse)
            ? "远侧私记·紫蓝"
            : state.farKnown && distance <= kSignalHorizonBits && (farPrivate & kViolet)
                ? "远侧私记·紫"
                : state.farKnown && distance <= kSignalHorizonBits && (farPrivate & kBluePulse)
                    ? "远侧私记·蓝" : "远侧折界";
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
    auto& feedback = context.feedback;
    feedback = {};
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
    if (state.firstUpdate) {
        state.firstUpdate = false;
        const int index = world.selectedTargetIndex;
        const bool targetChanged = input.wasPressed(Action::SelectPrevious) ||
                                   input.wasPressed(Action::SelectNext) || input.mousePressed;
        if (!targetChanged && index >= 0 && index < static_cast<int>(world.entities.size()) &&
            world.entities[static_cast<std::size_t>(index)].id == kEntityQinghe) {
            world.selectedTargetIndex = static_cast<int>(nearGate - world.entities.data());
            setNotice("近侧已选；Tab选远门，G辅助接近后X采样。", 4.0f);
        }
    }
    SceneEntity* selected = selectedEntity(world);
    if (input.wasPressed(Action::Scan) || input.wasPressed(Action::Interact))
        feedback.action = Cue::Reject;
    if (input.wasPressed(Action::Scan) && selected) {
        if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
            setNotice("G辅助接近到24u内，再按X采样。");
        } else if (selected->id == kEntityAnomalyGate1) {
            if (distance > kSignalHorizonBits) {
                setNotice("远门越过视界；等回波重现再采样。");
            } else {
                state.farKnown = true;
                feedback.action = Cue::Record;
                state.carriedViolet = true;
                state.lastFarRecords = farRecords;
                setNotice("远端记录已采；紫记可由舰载带回。", 3.5f);
            }
        } else if (selected->id == kEntityAnomalyGate0) {
            feedback.action = Cue::Record;
            setNotice("近端档已读取；对照远端独有位。", 3.0f);
        } else if (selected->kind == EntityKind::Station) {
            setNotice("站点不属此对；只采两侧折界的回波。");
        }
    }

    selected = selectedEntity(world);
    const bool optionPressed = input.wasPressed(Action::Option1) ||
                               input.wasPressed(Action::Option2) ||
                               input.wasPressed(Action::Option3);
    if (optionPressed) feedback.action = Cue::Reject;
    if (optionPressed && selected && selected->id != kEntityAnomalyGate0) {
        setNotice("记录改写只作用于近侧折界；请切回近门。");
    }
    if (selected && selected->id == kEntityAnomalyGate0) {
        const bool closeEnough = inRange(world, *nearGate, kTargetAcquireRangeUnits);
        if (input.wasPressed(Action::Option1)) {
            if (!closeEnough) {
                setNotice("近门24u内重放；G辅助接近。");
            } else {
                feedback.action = Cue::Record;
                setNotice("赤记本来两端共有；重复后距离不变。");
            }
        }
        if (input.wasPressed(Action::Option2)) {
            if (!closeEnough) {
                setNotice("近门24u内改写；G辅助接近。");
            } else {
                state.nearAmber = !state.nearAmber;
                feedback.action = Cue::Record;
                setNotice(state.nearAmber
                    ? "琥珀只在近端持有；写回后门距增加1bit。"
                    : "琥珀只在近端持有；擦除后门距减少1bit。");
            }
        }
        if (input.wasPressed(Action::Option3)) {
            if (!closeEnough) {
                setNotice("近门24u内改写；G辅助接近。");
            } else if (!state.carriedViolet) {
                setNotice("未载紫记；远端可达时先近距采样。");
            } else {
                state.nearViolet = !state.nearViolet;
                feedback.action = Cue::Record;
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
    if (distance != state.previousDistance) {
        if (distance == 0) feedback.event = Cue::Zero;
        else if (distance > kSignalHorizonBits) feedback.event = Cue::Loss;
        else if (state.previousDistance > kSignalHorizonBits) feedback.event = Cue::Return;
        else if (pulseChanged) feedback.event = Cue::Pulse;
    }
    state.previousDistance = distance;
    if (distance <= kSignalHorizonBits)
        feedback.field = distance == 0 ? 1.0f : distance == 1 ? 0.55f : 0.28f;
    farGate->position = add(nearGate->position, {0.0f, 0.0f, -distance * kUnitsPerBit});
    farGate->visible = distance != 0 && distance <= kSignalHorizonBits;
    farGate->selectable = farGate->visible;

    selected = selectedEntity(world);
    if (input.wasPressed(Action::Interact) && selected &&
        (selected->id == kEntityAnomalyGate0 || selected->id == kEntityAnomalyGate1)) {
        if (!inRange(world, *selected, kDockingRangeUnits)) {
            setNotice("G辅助接近到30u内，再按 Enter 穿行。");
        } else if (distance != 0) {
            setNotice("门距尚未归零；通行还未成立。", 3.0f);
        } else {
            signal::arriveBeyond(world, beyondBody);
            feedback.action = Cue::Cross;
            state.enteredBeyond = true;
        }
    } else if (input.wasPressed(Action::Interact) && selected &&
               selected->kind == EntityKind::Station) {
        setNotice("Enter只穿越已归零的门；站点用X采样。");
    }

    setHud(context, distance, pulseActive, nearGate, farGate, beyondBody);
}

} // namespace yonder
