#include "game.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace yonder {
namespace {

constexpr std::uint32_t kSharedRecord = 1u << 0;
constexpr std::uint32_t kVioletRecord = 1u << 1;
constexpr std::uint32_t kPulseRecord = 1u << 2;
constexpr std::uint32_t kSourceRecords = kVioletRecord;
constexpr int kSignalHorizonBits = 1;
constexpr float kUnitsPerBit = 80.0f;
constexpr float kPulsePeriod = 18.0f;
constexpr float kPulseStart = 7.0f;
constexpr float kPulseEnd = 11.0f;

struct AnomalyState {
    bool started{};
    bool hasViolet{};
    bool violetAtNearGate{};
    bool pulseWasActive{};
    bool complete{};
    float clock{};
    float feedbackTime{};
    std::string_view feedback{};
    Vec3 exitPosition{};
    std::array<HudRow, 3> rows{{
        {"信息距", "—"},
        {"回波", "静"},
        {"舰载", "空"},
    }};
};

AnomalyState state;

float length(Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 subtract(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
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

int recordDistance(std::uint32_t nearRecords, std::uint32_t farRecords) {
    // Independent fair one-bit records contribute exactly when only one side holds them.
    const std::uint32_t asymmetric = nearRecords ^ farRecords;
    int bits = 0;
    for (std::uint32_t value = asymmetric; value != 0; value >>= 1) {
        bits += static_cast<int>(value & 1u);
    }
    return bits;
}

void setFeedback(std::string_view text, float duration = 3.0f) {
    state.feedback = text;
    state.feedbackTime = duration;
}

void setHud(ModeContext& context, int distance, bool pulseActive, SceneEntity* gate0,
            SceneEntity* gate1) {
    auto& hud = context.hud;
    hud.mode = Mode::Anomaly;
    hud.title = "记录与视界";
    static constexpr std::array<std::string_view, 3> hints{
        "X 采样", "1/2 回放", "Enter 穿行"};
    hud.hints = hints;
    hud.rows = state.rows;

    if (state.complete) {
        hud.title = "视界已越过";
        hud.line1 = "折界穿过：远端落点已越过旧视界。";
        hud.line2 = "航路成立；Backspace 重开此异常。";
        hud.progress = 1.0f;
        if (gate1) {
            gate1->label = "远端出口";
            gate1->visible = true;
            gate1->selectable = false;
            gate1->activity = 1.0f;
            gate1->position = state.exitPosition;
        }
        return;
    }

    state.rows[0] = {"信息距", distance == 0 ? "0 bit" : distance == 1 ? "1 bit" : "失联 >1bit"};
    state.rows[1] = {"远端", !state.started ? "未采样" :
                              distance > kSignalHorizonBits ? "私记·越视界" :
                              pulseActive ? "新私记·在界" : "回波可达"};
    state.rows[2] = {"船载", state.hasViolet ? "紫记" : "空"};
    hud.rows = state.rows;
    hud.progress = state.violetAtNearGate ? (distance == 0 ? 0.88f : 0.68f)
                                           : (state.hasViolet ? 0.40f : 0.12f);

    if (state.feedbackTime > 0.0f) {
        hud.line1 = state.feedback;
        hud.line2 = state.violetAtNearGate
            ? (distance == 0 ? "两端可互相还原；近门30u内按 Enter 穿行。"
                             : "新私记擦除后距归零；等回波重现再穿行。")
            : "复制记录只在近门24u内生效；不向远端越界发送。";
    } else if (distance > kSignalHorizonBits) {
        hud.line1 = "回波失联：远端私记把信息距推过1bit视界。";
        hud.line2 = "它会周期擦除；等待旧回波回到视界。";
    } else if (distance == 0) {
        hud.line1 = "紫记已共持；两端可互相还原，信息距为0。";
        hud.line2 = "新航口已重合；近门30u内按 Enter 穿行。";
    } else if (state.violetAtNearGate) {
        hud.line1 = "紫记已共享；远端还留一份短暂私记。";
        hud.line2 = "私记擦除后归零；回波重现时可穿越。";
    } else if (state.hasViolet) {
        hud.line1 = "船载紫记与远端旧回波同码。";
        hud.line2 = "2 回放到近门：共享一位，信息距减1。";
    } else if (state.started) {
        hud.line1 = "近门缺紫记；远端旧回波曾留下它。";
        hud.line2 = "X 读取青穗，再带样本回门前。";
    } else {
        hud.line1 = "仅一端保有的独立位，才计入两门信息距。";
        hud.line2 = "通信视界1bit；通行门槛0bit。先读青穗旧记。";
    }

    if (gate0) {
        gate0->label = state.violetAtNearGate ? "近侧折界·共记" : "近侧折界";
        gate0->activity = distance == 0 ? 1.0f : pulseActive ? 0.25f : 0.55f;
    }
    if (gate1) {
        gate1->label = distance == 0 ? "零距出口" : "远端回波";
        gate1->visible = state.started && distance <= kSignalHorizonBits;
        gate1->selectable = distance == 0;
        gate1->activity = distance == 0 ? 1.0f : pulseActive ? 0.25f : 0.5f;
    }
}

} // namespace

void resetAnomaly() {
    state = {};
    state.rows[0] = {"信息距", "—"};
    state.rows[1] = {"回波", "静"};
    state.rows[2] = {"舰载", "空"};
}

void updateAnomaly(ModeContext& context) {
    auto& world = context.world;
    SceneEntity* gate0 = findEntity(world, kEntityAnomalyGate0);
    SceneEntity* gate1 = findEntity(world, kEntityAnomalyGate1);
    SceneEntity* qinghe = findEntity(world, kEntityQinghe);
    if (!gate0 || !gate1) {
        context.hud.mode = Mode::Anomaly;
        context.hud.title = "记录与视界";
        context.hud.line1 = "折界传感器尚未就绪。";
        context.hud.line2 = "Backspace 返回后重开。";
        context.hud.progress = 0.0f;
        return;
    }

    gate0->visible = true;
    gate0->selectable = true;
    gate0->radius = 8.0f;
    const Vec3 sourcePosition = qinghe ? qinghe->position : Vec3{};
    std::uint32_t nearRecords = kSharedRecord;
    if (state.violetAtNearGate) nearRecords |= kVioletRecord;
    const float initialSourceToNear =
        static_cast<float>(recordDistance(kSourceRecords, nearRecords)) * kUnitsPerBit;
    gate0->position = add(sourcePosition, {0.0f, 0.0f, -initialSourceToNear});

    const InputFrame& input = context.input;
    SceneEntity* selected = selectedEntity(world);
    if (input.wasPressed(Action::Scan) && selected) {
        if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
            setFeedback("太远：采样需在24u内。");
        } else if (selected->id == kEntityQinghe) {
            state.started = true;
            if (state.hasViolet) {
                setFeedback("青穗紫记已在舰载；记录可带行。");
            } else {
                state.hasViolet = true;
                setFeedback("青穗旧档：紫记已复制到舰载。");
            }
        } else if (selected->id == kEntityAnomalyGate0) {
            state.started = true;
            setFeedback("近门旧回波：远端曾留有紫记。");
        }
    }

    if (input.wasPressed(Action::Option1) && selected &&
        selected->id == kEntityAnomalyGate0) {
        if (!inRange(world, *gate0, kTargetAcquireRangeUnits)) {
            setFeedback("近门太远：回放需在24u内。");
        } else {
            state.started = true;
            setFeedback("赤记本就共持；重复副本不改信息距。");
        }
    }

    if (input.wasPressed(Action::Option2) && selected &&
        selected->id == kEntityAnomalyGate0) {
        if (!inRange(world, *gate0, kTargetAcquireRangeUnits)) {
            setFeedback("近门太远：回放需在24u内。");
        } else if (!state.hasViolet) {
            state.started = true;
            setFeedback("无紫样本：先在青穗近距读取，再带回。");
        } else if (state.violetAtNearGate) {
            setFeedback("紫记已经共持；重复不会继续缩距。");
        } else {
            state.violetAtNearGate = true;
            state.started = true;
            setFeedback("紫记已复制到近门；两端信息距减1bit。");
        }
    }

    if (state.started && !state.complete) {
        state.clock += context.dt;
        state.feedbackTime = std::max(0.0f, state.feedbackTime - context.dt);
    }

    const float phase = std::fmod(state.clock, kPulsePeriod);
    const bool pulseActive = state.started && phase >= kPulseStart && phase < kPulseEnd;
    const bool pulseChanged = pulseActive != state.pulseWasActive;
    if (pulseChanged && state.started && !state.complete) {
        setFeedback(pulseActive
            ? "远端新增私记：信息距+1，回波越过视界。"
            : "远端私记已擦除：回波回到视界内。", 3.5f);
    }
    state.pulseWasActive = pulseActive;

    nearRecords = kSharedRecord;
    if (state.violetAtNearGate) nearRecords |= kVioletRecord;
    std::uint32_t farRecords = kSharedRecord | kVioletRecord;
    if (pulseActive) farRecords |= kPulseRecord;
    const int distance = recordDistance(nearRecords, farRecords);
    const float sourceToNear =
        static_cast<float>(recordDistance(kSourceRecords, nearRecords)) * kUnitsPerBit;
    gate0->position = add(sourcePosition, {0.0f, 0.0f, -sourceToNear});
    const float sourceToFar =
        static_cast<float>(recordDistance(kSourceRecords, farRecords)) * kUnitsPerBit;
    const float nearToFar = static_cast<float>(distance) * kUnitsPerBit;
    if (!state.complete) {
        // Place the remote endpoint at the exact three side lengths from the bit metric.
        if (sourceToNear > 0.001f) {
            const float z = -(sourceToFar * sourceToFar - nearToFar * nearToFar +
                              sourceToNear * sourceToNear) / (2.0f * sourceToNear);
            const float x = std::sqrt(std::max(0.0f, sourceToFar * sourceToFar - z * z));
            gate1->position = add(sourcePosition, {x, 0.0f, z});
        } else {
            gate1->position = add(sourcePosition, {sourceToFar, 0.0f, 0.0f});
        }
    } else {
        gate1->position = state.exitPosition;
    }
    if (input.wasPressed(Action::Interact) && selected &&
        (selected->id == kEntityAnomalyGate0 || selected->id == kEntityAnomalyGate1)) {
        if (!inRange(world, *selected, kDockingRangeUnits)) {
            setFeedback("近距不足：穿越需在30u内。");
        } else if (distance != 0) {
            setFeedback("门距未归零；先让两端共享紫记。");
        } else {
            state.complete = true;
            const Vec3 exit = add(gate0->position, {320.0f, 160.0f, -900.0f});
            state.exitPosition = exit;
            world.ship.position = add(exit, {0.0f, 0.0f, 40.0f});
            world.ship.velocity = {};
            gate1->position = exit;
        }
    }

    setHud(context, distance, pulseActive, gate0, gate1);
}

} // namespace yonder
