#include "game.hpp"
#include "signal_common.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace yonder {
namespace {

constexpr float kPulseSpeed = 100.0f;
constexpr float kBodyAlongBaseline = 55.0f;
constexpr float kMouthAlongBaseline = 120.0f;
constexpr float kCandidateResidualToleranceSeconds = 0.01f;

struct ExploreState {
    float clock{};
    bool firstUpdate{true};
    bool bright{};
    bool bodyIdentified{};
    bool qingheMeasured{};
    bool gravelMeasured{};
    bool candidateChosen{};
    bool candidateScanned{};
    bool candidateVerified{};
    int hypothesis{};
    bool enteredBeyond{};
    std::string_view notice{};
    float noticeTime{};
    std::array<char, 16> qingheReturn{};
    std::array<char, 16> gravelReturn{};
    std::array<char, 16> liveReturn{};
    std::array<char, 16> candidateResidual{};
    std::array<HudRow, 5> rows{{
        {"冰镜码", "未识别"},
        {"青穗", "未测"},
        {"砾港", "未测"},
        {"即时回时", "—"},
        {"候选差", "—"},
    }};
};

ExploreState state;

Vec3 add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 subtract(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 scale(Vec3 v, float amount) {
    return {v.x * amount, v.y * amount, v.z * amount};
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

struct Baseline {
    Vec3 qinghe{};
    Vec3 gravel{};
    Vec3 axis{0.0f, 0.0f, -1.0f};
    float span{};
    Vec3 body{};
    Vec3 mouth{};
};

Baseline baselineFor(WorldState& world) {
    Baseline result;
    const auto* qinghe = findEntity(world, kEntityQinghe);
    const auto* gravel = findEntity(world, kEntityGravel);
    if (qinghe) result.qinghe = qinghe->position;
    if (gravel) result.gravel = gravel->position;
    Vec3 line = subtract(result.gravel, result.qinghe);
    result.span = length(line);
    if (result.span > 0.001f) result.axis = scale(line, 1.0f / result.span);
    result.body = add(result.qinghe, scale(result.axis, kBodyAlongBaseline));
    result.mouth = add(result.qinghe, scale(result.axis, kMouthAlongBaseline));
    return result;
}

Vec3 candidatePosition(const Baseline& baseline, int hypothesis) {
    float along = kMouthAlongBaseline;
    if (hypothesis == 2) along = baseline.span - kMouthAlongBaseline;
    if (hypothesis == 3) along = baseline.span * 0.5f;
    return add(baseline.qinghe, scale(baseline.axis, along));
}

float roundTrip(Vec3 from, Vec3 source) {
    return 2.0f * length(subtract(source, from)) / kPulseSpeed;
}

void formatReturn(std::array<char, 16>& buffer, float seconds) {
    std::snprintf(buffer.data(), buffer.size(), "%.1fs", seconds);
}

std::string_view candidateName(int hypothesis) {
    switch (hypothesis) {
        case 1: return "青穗侧";
        case 2: return "砾港侧";
        case 3: return "等距点";
        default: return "未预测";
    }
}

void setHud(ModeContext& context, SceneEntity* body, SceneEntity* mouth,
            const Baseline& baseline) {
    auto& hud = context.hud;
    hud.mode = Mode::Explore;
    hud.rows = state.rows;

    if (state.enteredBeyond || context.world.beyond) {
        signal::placeBeyondLandmark(body);
        signal::setBeyondHud(hud, Mode::Explore);
        return;
    }

    static constexpr std::array<std::string_view, 1> identifyHints{"X 识别"};
    static constexpr std::array<std::string_view, 1> sampleHints{"X 采样"};
    static constexpr std::array<std::string_view, 1> predictHints{"1/2/3 作预测"};
    static constexpr std::array<std::string_view, 2> verifyHints{"1/2/3 改预测", "X 核对"};
    static constexpr std::array<std::string_view, 1> enterHints{"Enter 穿门"};
    hud.title = "冰镜回声";
    hud.progress = 0.08f;
    hud.hints = identifyHints;
    if (state.bodyIdentified) {
        hud.title = "同源脉冲";
        hud.progress = 0.22f;
        hud.hints = sampleHints;
    }
    if (state.bodyIdentified && state.qingheMeasured && state.gravelMeasured) {
        hud.title = "两站测距";
        hud.progress = 0.55f;
        hud.hints = predictHints;
    }
    if (state.candidateChosen) {
        hud.title = candidateName(state.hypothesis);
        hud.progress = 0.68f;
        hud.hints = verifyHints;
    }
    if (state.candidateVerified) {
        hud.title = "回声闭合";
        hud.progress = 0.88f;
        hud.hints = enterHints;
    }

    const Vec3 source = state.candidateChosen ? baseline.mouth : baseline.body;
    formatReturn(state.liveReturn, roundTrip(context.world.ship.position, source));
    state.rows[0] = {"冰镜码", state.bodyIdentified
        ? (state.bright ? "亮·01/2s" : "暗·01/2s") : "未识别"};
    state.rows[1] = {"青穗", state.qingheMeasured ? std::string_view(state.qingheReturn.data()) : "未测"};
    state.rows[2] = {"砾港", state.gravelMeasured ? std::string_view(state.gravelReturn.data()) : "未测"};
    state.rows[3] = {state.candidateChosen ? "舰→源" : "镜体返时", state.liveReturn.data()};
    if (state.candidateChosen && state.candidateScanned && mouth) {
        formatReturn(state.candidateResidual, roundTrip(mouth->position, baseline.mouth));
        state.rows[4] = {"候选差", state.candidateResidual.data()};
    } else {
        state.rows[4] = {"候选差", "—"};
    }
    hud.rows = state.rows;

    if (state.noticeTime > 0.0f) {
        hud.line1 = state.notice;
        hud.line2 = state.candidateVerified
            ? "镜门30u内按 Enter，穿越后继续自由飞行。"
            : (state.candidateChosen
                ? "即时回时会随飞行变化；X 在候选点核对。"
                : "观测与预测都不自动驾驶；请亲自飞行。");
    } else if (state.candidateVerified) {
        hud.title = "回声闭合";
        hud.line1 = "预测点的回时归零；银蓝镜门稳定显现。";
        hud.line2 = "飞至镜门30u内按 Enter，亲自穿越。";
        hud.progress = 0.88f;
        hud.hints = enterHints;
        if (mouth) {
            mouth->label = "银蓝镜门";
            mouth->activity = 1.0f;
        }
        return;
    } else if (state.candidateChosen) {
        hud.title = candidateName(state.hypothesis);
        hud.line1 = "候选点已落在空间中；还不是已知航门。";
        hud.line2 = "候选点≤24u按 X 核对；差为0才成镜门。";
        hud.progress = 0.68f;
        hud.hints = verifyHints;
        if (mouth) {
            mouth->label = "候选回波";
            mouth->activity = 0.18f;
        }
        return;
    } else if (state.bodyIdentified && state.qingheMeasured && state.gravelMeasured) {
        hud.title = "两站测距";
        hud.line1 = "两处同源往返已留在接收谱。";
        hud.line2 = "短回时端更近；1青穗 / 2砾港 / 3等距。";
        hud.progress = 0.55f;
        hud.hints = predictHints;
    } else if (state.bodyIdentified) {
        hud.title = "同源脉冲";
        hud.line1 = "冰镜码01每2.0s重复；返时可测距离。";
        hud.line2 = "在青穗与砾港各采一次同源回波。";
        hud.progress = 0.22f + (state.qingheMeasured || state.gravelMeasured ? 0.12f : 0.0f);
        hud.hints = sampleHints;
    } else {
        hud.title = "冰镜回声";
        hud.line1 = "冰环体亮灭重复；接收返时随飞行变化。";
        hud.line2 = "飞近后按 X 识别周期，再追同源回波。";
        hud.progress = 0.08f;
        hud.hints = identifyHints;
    }

    if (state.noticeTime <= 0.0f && !state.candidateChosen &&
        state.bodyIdentified && !(state.qingheMeasured && state.gravelMeasured)) {
        hud.line1 = state.qingheMeasured ? "青穗回时已留；还需砾港的同源读数。"
                    : state.gravelMeasured ? "砾港回时已留；还需青穗的同源读数。"
                    : hud.line1;
    }
    if (body && !state.bodyIdentified) body->label = "冰环镜体";
    if (mouth && !state.candidateChosen) {
        mouth->visible = false;
        mouth->selectable = false;
        mouth->activity = 0.0f;
    }
}

} // namespace

void resetExplore() {
    state = {};
    state.qingheReturn.fill('\0');
    state.gravelReturn.fill('\0');
    state.liveReturn.fill('\0');
}

void updateExplore(ModeContext& context) {
    auto& feedback = context.feedback;
    feedback = {};
    auto& world = context.world;
    SceneEntity* body = findEntity(world, kEntitySignal0);
    SceneEntity* mouth = findEntity(world, kEntitySignal1);
    if (world.beyond) {
        setHud(context, body, mouth, {});
        return;
    }

    const Baseline baseline = baselineFor(world);
    const InputFrame& input = context.input;
    if (body) {
        body->label = "冰环镜体";
        body->position = baseline.body;
        body->radius = 10.0f;
        body->visible = true;
        body->selectable = true;
    }
    if (state.firstUpdate) {
        state.firstUpdate = false;
        const int index = world.selectedTargetIndex;
        const bool targetChanged = input.wasPressed(Action::SelectPrevious) ||
                                   input.wasPressed(Action::SelectNext) || input.mousePressed;
        if (!targetChanged && body && index >= 0 &&
            index < static_cast<int>(world.entities.size()) &&
            world.entities[static_cast<std::size_t>(index)].id == kEntityQinghe) {
            world.selectedTargetIndex =
                static_cast<int>(body - world.entities.data());
        }
    }
    if (mouth) {
        mouth->radius = 8.0f;
        if (state.candidateChosen) {
            mouth->label = state.candidateVerified ? "银蓝镜门" : "候选回波";
            mouth->position = candidatePosition(baseline, state.hypothesis);
            mouth->visible = true;
            mouth->selectable = true;
            mouth->activity = state.candidateVerified ? 1.0f : 0.18f;
        } else {
            mouth->visible = false;
            mouth->selectable = false;
            mouth->activity = 0.0f;
        }
    }

    state.clock += context.dt;
    state.noticeTime = std::fmax(0.0f, state.noticeTime - context.dt);
    SceneEntity* selected = selectedEntity(world);
    const bool bright = std::fmod(state.clock, 2.0f) < 1.0f;
    if (body) {
        body->activity = bright ? 1.0f : 0.05f;
        if (bright != state.bright && !state.candidateChosen &&
            (selected == body || (!state.bodyIdentified && inRange(world, *body, 80)))) {
            feedback.event = Cue::Pulse;
            feedback.dimPulse = !bright;
        }
    }
    state.bright = bright;

    if (input.wasPressed(Action::Scan) && selected) {
        feedback.action = Cue::Reject;
        if (!inRange(world, *selected, kTargetAcquireRangeUnits)) {
            state.notice = "G辅助接近至24u，再按X采样。";
            state.noticeTime = 3.0f;
        } else if (selected->id == kEntitySignal0) {
            feedback.action = Cue::Record;
            if (!state.bodyIdentified) {
                state.bodyIdentified = true;
                state.notice = "识别完成：01 周期码每2.0s重复。";
            } else {
                state.notice = "同一脉冲仍稳定重复；相位没有漂移。";
            }
            state.noticeTime = 3.0f;
        } else if (selected->id == kEntityQinghe || selected->id == kEntityGravel) {
            if (!state.bodyIdentified) {
                state.notice = "先识别冰镜体；否则无法确认同源脉冲。";
            } else if (selected->id == kEntityQinghe) {
                feedback.action = Cue::Record;
                state.qingheMeasured = true;
                formatReturn(state.qingheReturn,
                             roundTrip(selected->position, baseline.mouth));
                state.notice = "青穗同源回时已记入谱。";
            } else {
                feedback.action = Cue::Record;
                state.gravelMeasured = true;
                formatReturn(state.gravelReturn,
                             roundTrip(selected->position, baseline.mouth));
                state.notice = "砾港同源回时已记入谱。";
            }
            state.noticeTime = 3.0f;
        } else if (selected->kind == EntityKind::Station) {
            state.notice = "这处不在测距基线；用青穗与砾港采样。";
            state.noticeTime = 3.0f;
        } else if (selected->id == kEntitySignal0) {
            state.notice = "冰镜体是脉冲源；用 X 识别它的周期。";
            state.noticeTime = 3.0f;
        } else if (selected->id == kEntitySignal1 && state.candidateChosen) {
            const float residual = roundTrip(selected->position, baseline.mouth);
            state.candidateScanned = true;
            formatReturn(state.candidateResidual, residual);
            if (residual <= kCandidateResidualToleranceSeconds) {
                feedback.action = Cue::Zero;
                state.candidateVerified = true;
                selected->label = "银蓝镜门";
                selected->activity = 1.0f;
                state.notice = "候选与同源点重合；银蓝镜门稳定。";
            } else {
                state.notice = "候选差仍非零；当前预测不成立。";
            }
            state.noticeTime = 3.5f;
        }
    }

    selected = selectedEntity(world);
    int requestedHypothesis = 0;
    if (input.wasPressed(Action::Option1)) requestedHypothesis = 1;
    if (input.wasPressed(Action::Option2)) requestedHypothesis = 2;
    if (input.wasPressed(Action::Option3)) requestedHypothesis = 3;
    if (requestedHypothesis != 0) {
        if (!state.bodyIdentified || !state.qingheMeasured || !state.gravelMeasured) {
            feedback.action = Cue::Reject;
            state.notice = "先留两处同源回时，再提出位置预测。";
            state.noticeTime = 3.0f;
        } else if (!state.candidateVerified) {
            feedback.action = Cue::Select;
            if (state.candidateChosen && state.hypothesis != requestedHypothesis) {
                state.candidateScanned = false;
                state.candidateResidual.fill('\0');
            }
            state.hypothesis = requestedHypothesis;
            state.candidateChosen = true;
            if (mouth) {
                mouth->label = "候选回波";
                mouth->position = candidatePosition(baseline, requestedHypothesis);
                mouth->visible = true;
                mouth->selectable = true;
                mouth->activity = 0.18f;
            }
            state.notice = "预测已落在空间中；飞去核对回时。";
            state.noticeTime = 3.0f;
        }
    }

    selected = selectedEntity(world);
    if (input.wasPressed(Action::Interact) && selected) {
        feedback.action = Cue::Reject;
        if (selected->id == kEntitySignal1) {
            if (!state.candidateVerified) {
                state.notice = "这是候选回波；X 核对后才会成为镜门。";
                state.noticeTime = 3.0f;
            } else if (inRange(world, *selected, kDockingRangeUnits)) {
                signal::arriveBeyond(world, body);
                feedback.action = Cue::Cross;
                state.notice = "穿越完成";
                state.noticeTime = 0.0f;
                state.enteredBeyond = true;
            } else {
                state.notice = "G辅助接近至30u，再按 Enter 穿门。";
                state.noticeTime = 3.0f;
            }
        } else if (selected->kind == EntityKind::Station) {
            state.notice = "台站只接受 X 测量；Enter 留给稳定镜门。";
            state.noticeTime = 3.0f;
        } else if (selected->id == kEntitySignal0) {
            state.notice = "冰镜体只发回声；按 X 识别，不需 Enter。";
            state.noticeTime = 3.0f;
        }
    }

    if (state.candidateChosen && mouth) {
        const float range = length(subtract(mouth->position, world.ship.position));
        feedback.field = std::fmax(0.0f, 1.0f - range / 150.0f) *
                         (state.candidateVerified ? 1.0f : 0.45f);
    }
    setHud(context, body, mouth, baseline);
}

} // namespace yonder
