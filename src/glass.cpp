#include "game.hpp"

#include <wyrm/render2d.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <string_view>

namespace yonder {
namespace {

using namespace wyrm::render2d;
using glm::vec2;
using std::string_view;
constexpr float pi = std::numbers::pi_v<float>;
constexpr Color ivory{1, .97f, .89f};
constexpr Color silver{.78f, .85f, .89f};
constexpr Color gold{1, .73f, .35f};
constexpr Color cyan{.46f, .90f, .97f};
constexpr Color ink{.012f, .035f, .065f};
constexpr Color fade(Color c, float a) { return {c.r, c.g, c.b, a}; }

struct Glass {
    SpriteBatch& b;
    Font& font;
    float em = font.measureText("星").x;

    // Anchor text on the optical centre line, not the CJK font's top bearing.
    void text(string_view s, float x, float y, float size, Color c, float align = 0, float limit = 0) const {
        auto layout = font.layoutText(s, {.scale = size / em});
        if (limit > 0 && layout.size().x > limit)
            layout = font.layoutText(s, {.scale = size / em * limit / layout.size().x});
        b.drawText(layout, {x, y}, {align, .54f}, c);
    }

    void wash(Rect r, Color c) const {
        constexpr int steps = 80;
        const float w = r.width / steps;
        for (int i = 0; i < steps; ++i) {
            float t = float(i) / steps;
            b.drawRect({r.x + i * w, r.y, w, r.height}, fade(c, c.a * (1 - t * t * (3 - 2 * t))));
        }
    }

    // YONDER. The break in the O is the crossing of a point of light over a limb.
    void wordmark() const {
        b.pushTransform({84, 118});
        for (float w : {5.f, 4.f}) {
            Color c = w > 4 ? fade(ivory, .46f) : ivory;
            b.drawLine({1, 0}, {28, 32}, c, w);
            b.drawLine({55, 0}, {28, 32}, c, w);
            b.drawLine({28, 31}, {28, 56}, c, w);
            b.drawArc({105, 28}, 28, -.44f, 2 * pi - .64f, c, w, 64);
            b.drawLine({162, 56}, {162, 0}, c, w);
            b.drawLine({162, 1}, {208, 55}, c, w);
            b.drawLine({208, 56}, {208, 0}, c, w);
            b.drawLine({242, 0}, {242, 56}, c, w);
            for (float y : {2.f, 54.f}) b.drawLine({242, y}, {265, y}, c, w);
            b.drawArc({265, 28}, 26, -pi / 2, pi, c, w);
            for (float y : {2.f, 54.f}) b.drawLine({321, y}, {364, y}, c, w);
            b.drawLine({321, 28}, {357, 28}, c, w);
            b.drawLine({321, 26}, {321, 56}, c, w);
            b.drawLine({395, 0}, {395, 56}, c, w);
            for (float y : {2.f, 32.f}) b.drawLine({395, y}, {423, y}, c, w);
            b.drawArc({423, 17}, 15, -pi / 2, pi, c, w);
            b.drawLine({418, 32}, {439, 56}, c, w);
        }
        for (float s : {-1.f, 1.f}) {
            b.drawTriangle({125.5f, 8.5f + 15 * s}, {123, 8.5f}, {128, 8.5f}, gold);
            b.drawTriangle({125.5f + 10 * s, 8.5f}, {125.5f, 6}, {125.5f, 11}, gold);
        }
        b.popTransform();
        b.drawRect({84, 213, 131, 1}, fade(gold, .52f));
        b.drawRect({393, 213, 131, 1}, fade(gold, .52f));
        text("视   界   逃   逸", 304, 213, 20, ivory, .5f);
    }

    void key(string_view name, string_view action, float x, float y, float w) const {
        b.drawRectOutline({x, y - 11, w, 22}, fade(silver, .42f));
        text(name, x + w / 2, y, 13, ivory, .5f);
        text(action, x + w + 9, y, 14, silver);
    }
};

constexpr float menuLeft = 84, menuTop = 283, menuWidth = 442, menuPitch = 65;
constexpr std::array<string_view, 4> numbers{"01", "02", "03", "04"};
constexpr std::array<string_view, 4> titles{"星 空 探 险", "星 际 商 人", "活 的 星 海", "空 间 异 常"};
constexpr std::array<string_view, 4> captions{"追踪信号，绘出未知航路", "在星港间运送紧俏货物",
                                              "一艘船，牵动文明的兴衰", "让遥远的两地彼此靠近"};

void soundKey(const Glass& g, const HudFrame& hud, float x, float y) {
    if (hud.audioUnavailable) g.text("无音频", x, y, 14, silver);
    else g.key("M", hud.muted ? "开声" : "静音", x, y, 24);
}

void menu(const Glass& g, int choice, const HudFrame& hud) {
    auto& b = g.b;
    g.wash({0, 0, 710, 720}, fade(ink, .72f));
    g.wordmark();
    for (int i = 0; i < 4; ++i) {
        const bool active = i == choice;
        const float y = menuTop + (i + .5f) * menuPitch;
        if (active) {
            g.wash({menuLeft, y - 27, menuWidth, 54}, fade(gold, .19f));
            b.drawRect({menuLeft, y - 27, 3, 54}, gold);
            b.drawLine({499, y - 6}, {506, y}, gold, 2);
            b.drawLine({499, y + 6}, {506, y}, gold, 2);
        }
        g.text(numbers[i], 105, y, 16, active ? gold : fade(silver, .73f));
        b.drawRect({144, y - 8, 1, 16}, active ? gold : fade(silver, .35f));
        g.text(titles[i], 164, y, 22, active ? gold : ivory);
        g.text(captions[i], 301, y, 15, active ? ivory : fade(silver, .85f));
    }
    g.key("↑ ↓", "选择", 84, 630, 39);
    g.key("Enter", "启航", 194, 630, 51);
    g.key("Esc", "退出", 316, 630, 36);
    soundKey(g, hud, 424, 630);
}

// Keep the sightline clear between the two upper instrument clusters.
struct Clearance {
    float left{};
    Rect right{};

    float ceiling(float x) const {
        if (x < 532) return left;
        if (x > right.x - 28) return right.y + right.height;
        return 0;
    }
};

float mission(const Glass& g, const HudFrame& hud) {
    const int i = static_cast<int>(hud.mode) - 1;
    auto& b = g.b;
    auto brief = g.font.layoutText(hud.line1, {.maxWidth = 450, .scale = 17 / g.em});
    auto note = g.font.layoutText(hud.line2, {.maxWidth = 450, .scale = 16 / g.em});
    float y = 62;
    float h = y + (hud.line1.empty() ? 0 : brief.size().y) + (hud.line2.empty() ? 0 : note.size().y + 5) + 12;
    b.drawRect({21, 18, 483, h - 18}, fade(ink, .69f));
    b.drawRect({21, 18, 3, 33}, gold);
    g.text(numbers[i], 38, 38, 15, gold);
    g.text(titles[i], 73, 38, 18, ivory);
    g.text(hud.title, 487, 38, 16, cyan, 1, 300);
    b.drawRect({38, 56, 449, 1}, fade(silver, .25f));
    if (!hud.line1.empty()) {
        b.drawText(brief, {38, y}, {}, ivory);
        y += brief.size().y;
    }
    if (!hud.line2.empty()) b.drawText(note, {38, y + 5}, {}, silver);
    if (hud.progress >= 0) {
        b.drawRect({21, h, 483, 3}, fade(cyan, .24f));
        if (hud.progress > 0) b.drawRect({21, h, 483 * std::min(1.f, hud.progress), 3}, cyan);
    }
    return h;
}

Rect readings(const Glass& g, std::span<const HudRow> rows, const SceneEntity* target) {
    if (rows.empty()) return {};
    auto& b = g.b;
    float width = 272;
    for (const auto& [key, value] : rows) {
        float margin = key.empty() ? 33 : 153;
        int columns = 1 + std::count(value.begin(), value.end(), '\t');
        float content = columns > 1 ? columns * 64.f : g.font.measureText(value, 16 / g.em).x;
        width = std::clamp(margin + content, width, 473.f);
    }
    Rect box{1259 - width, 18, width, 20 + rows.size() * 26.f};
    b.drawRect(box, fade(ink, .76f));
    b.drawRect({1256, 18, 3, 33}, cyan);
    float y = 41;
    for (const auto& [key, value] : rows) {
        bool selected = target && !key.empty() && key == target->label;
        if (selected) b.drawRect({box.x, y - 13, width, 26}, fade(gold, .14f));
        if (key.empty() || value.empty()) {
            g.text(key.empty() ? value : key, box.x + 16, y, 15, key.empty() ? silver : cyan, 0, width - 33);
        } else {
            g.text(key, box.x + 16, y, 16, selected ? gold : cyan, 0, 108);
            // Tabs align comparable figures across ports as their prices change.
            auto cells = value;
            int columns = 1 + std::count(value.begin(), value.end(), '\t');
            float pitch = (width - 153) / columns;
            for (int i = columns - 1; i >= 0; --i) {
                auto tab = cells.find('\t');
                g.text(cells.substr(0, tab), 1242 - i * pitch, y, 16, ivory, 1, pitch - 5);
                if (tab != string_view::npos) cells.remove_prefix(tab + 1);
            }
        }
        y += 26;
    }
    return box;
}

// Positive means the separation is shrinking, not necessarily that we are thrusting.
float closingSpeed(const FlightState& ship, const SceneEntity& target) {
    auto delta = [](Vec3 a, Vec3 b) { return glm::vec3{a.x - b.x, a.y - b.y, a.z - b.z}; };
    const auto direction = delta(target.position, ship.position);
    const float distance = glm::length(direction);
    if (distance < .001f) return 0;
    const float rate = glm::dot(delta(ship.velocity, target.velocity), direction) / distance;
    // Ignore sub-step corrections while the approach pilot holds position.
    float deadband = ship.assist && distance <= kTargetAcquireRangeUnits ? .8f : .1f;
    return std::abs(rate) < deadband ? 0.f : rate;
}

// Report reach only. Whether a scan, a purchase or a crossing is possible
// depends on the active mode's knowledge, resources and other conditions.
void rangeReadout(const Glass& g, Mode mode, const SceneEntity& target, float distance, float closing) {
    g.b.drawRect({976, 604, 283, 51}, fade(ink, .82f));
    g.b.drawRect({1256, 604, 3, 51}, gold);
    g.text(target.label, 991, 618, 17, gold, 0, 150);
    char units[32];
    // Avoid displaying 24.0 for a contact just beyond a 24 u threshold.
    float shown = distance > kTargetAcquireRangeUnits ? std::ceil(distance * 10) / 10 : distance;
    std::snprintf(units, sizeof units, distance < 100 ? "%.1f u" : "%.0f u", shown);
    g.text(units, 1242, 618, 19, ivory, 1, 95);
    if (closing == 0) {
        g.text("间距稳定", 991, 642, 14, silver);
    } else {
        std::snprintf(units, sizeof units, "%s %.1f u/s", closing > 0 ? "接近" : "远离", std::abs(closing));
        g.text(units, 991, 642, 14, closing > 0 ? cyan : gold, 0, 123);
    }

    auto threshold = [&](float limit, const char* name, string_view inside) {
        std::snprintf(units, sizeof units, "%s ≤%.0f u", name, limit);
        if (distance <= limit) g.text(inside, 1242, 642, 14, cyan, 1);
        else g.text(units, 1242, 642, 14, silver, 1);
    };
    if (mode == Mode::Trade || mode == Mode::Living) {
        threshold(kDockingRangeUnits, "港区", "港区内");
    } else if (mode == Mode::Explore && target.id == kEntitySignal1) {
        threshold(kDockingRangeUnits, "航口", "航口范围内");
    } else if (mode == Mode::Explore || target.id == kEntityQinghe) {
        threshold(kTargetAcquireRangeUnits, "扫描", "扫描范围内");
    } else if (target.kind == EntityKind::Anomaly) {
        if (target.id == kEntityAnomalyGate0 && distance <= kDockingRangeUnits)
            threshold(kTargetAcquireRangeUnits, "门区内 · 近距", "门区内 · 近距");
        else
            threshold(kDockingRangeUnits, "门区", "门区内");
    }
}

void flightDeck(const Glass& g, const WorldState& world, const HudFrame& hud, const SceneEntity* target,
                float closing) {
    auto& b = g.b;
    if (!hud.showControls) b.pushTransform({0, 45});
    auto v = world.ship.velocity;
    char speed[24];
    std::snprintf(speed, sizeof speed, "%.1f", std::hypot(v.x, v.y, v.z));
    b.drawRect({21, 604, 240, 51}, fade(ink, .72f));
    b.drawRect({21, 604, 3, 51}, cyan);
    g.text(world.ship.assist ? "辅助飞行" : "手动飞行", 38, 629, 16, cyan);
    g.text(speed, 194, 629, 27, ivory, 1, 79);
    g.text("u/s", 203, 632, 15, silver);

    if (target && std::isfinite(world.targetDistance))
        rangeReadout(g, hud.mode, *target, world.targetDistance, closing);

    if (!hud.showControls) {
        b.drawRect({551, 612, 178, 35}, fade(ink, .72f));
        g.key("H", "操作", 569, 629, 24);
        soundKey(g, hud, 651, 629);
        b.popTransform();
        return;
    }
    if (!hud.hints.empty()) {
        std::string actions;
        for (auto hint : hud.hints) {
            if (!actions.empty()) actions += "     ";
            actions += hint;
        }
        const float w = std::min(640.f, g.font.measureText(actions, 17 / g.em).x) + 30;
        b.drawRect({628 - w / 2, 610, w, 39}, fade(ink, .76f));
        g.text(actions, 628, 629, 17, gold, .5f, 640);
    }

    b.drawRect({0, 665, 1280, 55}, fade(ink, .83f));
    b.drawRect({0, 665, 1280, 1}, fade(silver, .24f));
    g.key("W S", "进退", 17, 691, 35);
    g.key("A D", "偏航", 99, 691, 35);
    g.key("↑ ↓", "俯仰", 181, 691, 35);
    g.key("Q E", "滚转", 263, 691, 35);
    g.key("Z C", "横移", 345, 691, 35);
    g.key("R F", "升降", 427, 691, 35);
    g.key("Space", "制动", 509, 691, 49);
    g.key("Tab/Shift+Tab", "切换或点选", 606, 691, 103);
    g.key("G", world.ship.assist ? "取消接近" : "自动接近", 801, 691, 22);
    g.key("Backspace", "重开", 905, 691, 79);
    g.key("Esc", "菜单", 1035, 691, 35);
    g.key("H", "收起", 1121, 691, 24);
    soundKey(g, hud, 1202, 691);
}

void stroke(SpriteBatch& b, vec2 from, vec2 to, Color color, float width = 2) {
    b.drawLine(from, to, fade(ink, .85f), width + 2);
    b.drawLine(from, to, color, width);
}

void targetTag(const Glass& g, vec2 p, string_view name, Clearance hud, float radius = 0) {
    float w = std::min(144.f, g.font.measureText(name, 15 / g.em).x) + 16;
    float left = p.y < hud.left + 20 ? 512 : 12;
    float right = p.y < hud.right.y + hud.right.height + 20 ? hud.right.x - 8 : 1268;
    // Prefer labelling beside the limb rather than over the docking ring.
    float offset = radius + 21;
    if (radius > 0 && p.x + offset + w < right)
        p.x += offset + w / 2;
    else if (radius > 0 && p.x - offset - w > left)
        p.x -= offset + w / 2;
    else {
        p.x = std::clamp(p.x, left + w / 2, right - w / 2);
        p.y += p.y > 540 ? -34 : 34;
    }
    g.b.drawRect({p.x - w / 2, p.y - 12, w, 24}, fade(ink, .84f));
    g.text(name, p.x, p.y, 15, gold, .5f, 144);
}

void reticle(SpriteBatch& b, vec2 p, float radius, Clearance hud, float closing) {
    const float arc = std::clamp(.47f * radius, 13.f, 28.f) / radius;
    for (float side : {-1.f, 1.f}) {
        vec2 rim{p.x + radius * side, p.y};
        if (rim.x < 15 || rim.x > 1265 || rim.y < hud.ceiling(rim.x) + arc * radius + 2) continue;
        float start = (side < 0 ? pi : 0) - arc;
        b.drawArc(p, radius, start, 2 * arc, fade(ink, .84f), 4, 16);
        b.drawArc(p, radius, start, 2 * arc, gold, 2, 16);
        // A pair of inward / outward ticks shows closing or separating motion.
        if (closing == 0) {
            stroke(b, rim + vec2{4 * side, 0}, rim + vec2{11 * side, 0}, gold);
        } else {
            float tip = closing > 0 ? 5 : 10;
            for (float y : {-5.f, 5.f})
                stroke(b, rim + vec2{tip * side, 0}, rim + vec2{(15 - tip) * side, y}, gold);
        }
    }
}

void navigation(const Glass& g, const WorldState& world, Clearance hud, const SceneEntity* target,
                float closing) {
    auto& b = g.b;
    constexpr vec2 center{640, 360};
    constexpr float bottom = 570;
    auto at = target ? projectToScreen(target->position, world.camera) : ScreenPoint{};
    vec2 p{at.x, at.y};
    float radius = 0;
    if (target && at.visible) {
        // Orbit's nominal station radius describes the ring; the solar arms
        // at Ember extend to 1.5 times that radius.
        float span = target->id == kEntityEmber ? 1.55f : 1.16f;
        float focal = center.y / std::tan(.5f * world.camera.verticalFovRadians);
        radius = std::clamp(span * target->radius * focal / at.depth + 8, 18.f, 272.f);
    }
    if (!world.ship.assist && (!at.visible || glm::distance(p, center) > radius + 24)) {
        for (float x : {-1.f, 1.f})
            stroke(b, center + vec2{x * 9, 0}, center + vec2{x * 17, 0}, silver, 1);
        b.drawCircle(center, 1.5f, ivory);
    }

    auto clear = [&](ScreenPoint point, float margin) {
        return point.visible && point.x > margin && point.x < 1280 - margin &&
               point.y > hud.ceiling(point.x) + margin && point.y < bottom;
    };
    // Draw the lock last: nearby contacts should never paint over its label.
    for (const auto& e : world.entities) {
        if (!e.visible || !e.selectable || &e == target) continue;
        auto point = projectToScreen(e.position, world.camera);
        if (!clear(point, 10)) continue;
        // Both ends of an anomaly can occupy the same point.
        if (at.visible && point.depth >= at.depth && glm::distance(p, {point.x, point.y}) < radius * .7f)
            continue;
        for (float sx : {-6.f, 6.f})
            for (float sy : {-6.f, 6.f})
                stroke(b, {point.x + sx, point.y}, {point.x, point.y + sy}, cyan, 1.5f);
    }
    if (!target) return;

    if (clear(at, 26)) {
        reticle(b, p, radius, hud, closing);
        targetTag(g, p, target->label, hud, radius);
        return;
    }

    // Orbit projects using absolute depth, preserving the bearing behind us.
    vec2 d = glm::distance(p, center) > .01f ? glm::normalize(p - center) : vec2{1, 0};
    constexpr float inset = 34;
    float k = 1 / std::max(std::abs(d.x) / (center.x - inset),
                           d.y > 0 ? d.y / (bottom - center.y) : -d.y / (center.y - inset));
    if (d.y < 0) {
        float y = hud.ceiling(center.x + k * d.x) + inset;
        k = std::min(k, (center.y - y) / -d.y);
    }
    vec2 tip = center + k * d;
    for (float side : {-1.f, 1.f}) stroke(b, tip, tip - d * 15.f + side * vec2{-d.y, d.x} * 8.f, gold, 3);
    if (at.depth < 0) targetTag(g, tip, "后方 · " + std::string(target->label), hud);
    else targetTag(g, tip, target->label, hud);
}

} // namespace

int menuHit(float x, float y, float w, float h) {
    const float scale = std::min(w / 1280.f, h / 720.f);
    if (scale <= 0) return -1;
    x = (x - w / 2) / scale + 640 - menuLeft;
    y = (y - h / 2) / scale + 360 - menuTop;
    return x >= 0 && x < menuWidth && y >= 0 && y < 4 * menuPitch ? int(y / menuPitch) : -1;
}

void drawHud(SpriteBatch& batch, Font& font, const WorldState& world, const HudFrame& hud, int menuChoice) {
    Glass g{batch, font};
    if (hud.mode == Mode::Menu) {
        menu(g, menuChoice, hud);
        return;
    }
    const int i = world.selectedTargetIndex;
    const SceneEntity* target = nullptr;
    if (i >= 0 && i < int(world.entities.size())) {
        const auto& e = world.entities[i];
        if (e.visible && e.selectable) target = &e;
    }
    const Clearance panels{mission(g, hud), readings(g, hud.rows, target)};
    const float closing = target ? closingSpeed(world.ship, *target) : 0;
    navigation(g, world, panels, target, closing);
    flightDeck(g, world, hud, target, closing);
}

} // namespace yonder
