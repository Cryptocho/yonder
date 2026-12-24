#include "game.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace {

using namespace yonder;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b, float epsilon = 1.0e-3f) {
    return std::abs(a - b) <= epsilon;
}

Vec3 offset(Vec3 p, float x, float y, float z) {
    return {p.x + x, p.y + y, p.z + z};
}

float distance(Vec3 a, Vec3 b) {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

std::array<SceneEntity, 8> makeEntities() {
    return {{
        {kEntityQinghe, "青穗", EntityKind::Station, {-16, 6, -9}, {}, 10, true, true, 0},
        {kEntityGravel, "砾港", EntityKind::Station, {-60, 48, -342}, {}, 10, true, true, 0},
        {kEntityEmber, "烬环", EntityKind::Station, {290, -60, -380}, {}, 10, true, true, 0},
        {kEntityFarLamp, "远灯", EntityKind::Station, {95, 114, 424}, {}, 10, true, true, 0},
        {kEntitySignal0, "信标", EntityKind::Signal, {}, {}, 4, false, false, 0},
        {kEntitySignal1, "回波", EntityKind::Signal, {}, {}, 4, false, false, 0},
        {kEntityAnomalyGate0, "异常入口", EntityKind::Anomaly, {}, {}, 8, false, false, 0},
        {kEntityAnomalyGate1, "异常出口", EntityKind::Anomaly, {}, {}, 8, false, false, 0},
    }};
}

void setPressed(InputFrame& input, Action action) {
    input.pressed.fill(false);
    input.pressed[static_cast<std::size_t>(action)] = true;
}

void clearPressed(InputFrame& input) {
    input.pressed.fill(false);
}

void exploreStep(WorldState& world, InputFrame& input, HudFrame& hud, float dt) {
    ModeContext context{dt, input, world, hud};
    updateExplore(context);
}

void anomalyStep(WorldState& world, InputFrame& input, HudFrame& hud, float dt) {
    ModeContext context{dt, input, world, hud};
    updateAnomaly(context);
}

void testExploreUsesMeasuredEchoesAndRejectsWrongHypotheses() {
    auto entities = makeEntities();
    WorldState world{};
    world.entities = entities;
    InputFrame input{};
    HudFrame hud{};
    resetExplore();
    world.selectedTargetIndex = 0;
    exploreStep(world, input, hud, 0.0f);
    expect(entities[4].visible && entities[4].selectable, "icy mirror is discoverable at launch");
    expect(world.selectedTargetIndex == 4, "stock Qinghe target gives way to actionable icy mirror");
    expect(!entities[5].visible, "unproven mirror mouth remains hidden");
    world.selectedTargetIndex = 1;
    exploreStep(world, input, hud, 0.0f);
    expect(world.selectedTargetIndex == 1, "later player target choice is never overridden");

    world.ship.position = entities[4].position;
    world.selectedTargetIndex = 4;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "亮·01/2s", "X identifies a repeating 01 pulse");

    world.ship.position = offset(entities[0].position, 24.01f, 0, 0);
    world.selectedTargetIndex = 0;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.rows[1].value == "未测", "station sample outside 24u is rejected");
    world.ship.position = offset(entities[0].position, 24.0f, 0, 0);
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.rows[1].value == "2.4s", "24u sample stores the Qinghe return time");

    world.ship.position = offset(entities[1].position, 24.0f, 0, 0);
    world.selectedTargetIndex = 1;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.rows[2].value == "4.4s", "second station stores a distinct return time");
    expect(hud.title == "两站测距", "two observations enable a prediction, not a waypoint");
    expect(!world.beyond, "measurements do not enter the pocket");

    setPressed(input, Action::Option2);
    exploreStep(world, input, hud, 0.0f);
    expect(entities[5].visible && hud.title == "砾港侧", "wrong hypothesis creates a testable echo");
    expect(hud.rows[4].value == "—", "a prediction does not reveal its candidate difference before a local scan");
    world.ship.position = offset(entities[5].position, 23.0f, 0, 0);
    world.ship.assist = true;
    world.selectedTargetIndex = 5;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(entities[5].activity < 0.5f && hud.rows[4].value != "—" && hud.rows[4].value != "0.0s",
           "assist-range false hypothesis fails by candidate-to-source residual");
    setPressed(input, Action::Interact);
    exploreStep(world, input, hud, 0.0f);
    expect(!world.beyond, "unverified candidate cannot be crossed");

    setPressed(input, Action::Option3);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.title == "等距点" && hud.rows[4].value == "—",
           "switching hypotheses invalidates the prior candidate scan");
    world.ship.position = offset(entities[5].position, 23.0f, 0, 0);
    world.selectedTargetIndex = 5;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(entities[5].activity < 0.5f, "midpoint hypothesis is independently testable");

    setPressed(input, Action::Option1);
    exploreStep(world, input, hud, 0.0f);
    expect(hud.rows[4].value == "—", "a new hypothesis stays unmeasured until scanned locally");
    world.ship.position = offset(entities[5].position, 23.0f, 0, 0);
    world.selectedTargetIndex = 5;
    setPressed(input, Action::Scan);
    exploreStep(world, input, hud, 0.0f);
    expect(entities[5].label == "银蓝镜门", "zero residual verifies the Qinghe-side prediction");
    expect(hud.rows[3].value == "0.5s" && hud.rows[4].value == "0.0s",
           "ship is still 23u away while the candidate itself matches the source");
    expect(!world.beyond, "verification alone does not cross the route");

    world.ship.position = offset(entities[5].position, 30.01f, 0, 0);
    world.selectedTargetIndex = 5;
    world.ship.assist = true;
    world.ship.velocity = {3, 2, -1};
    world.ship.yaw = 0.5f;
    setPressed(input, Action::Interact);
    exploreStep(world, input, hud, 0.0f);
    expect(!world.beyond, "entry outside 30u is rejected");
    world.ship.position = offset(entities[5].position, 30.0f, 0, 0);
    setPressed(input, Action::Interact);
    exploreStep(world, input, hud, 0.0f);
    expect(world.beyond, "verified mirror mouth crosses at 30u");
    expect(!world.ship.assist && world.ship.velocity.x == 0.0f && world.ship.yaw == 0.0f,
           "landing clears assist, velocity and rotation");
    expect(world.selectedTargetIndex == 4 && entities[4].visible && entities[4].radius == 14.0f,
           "beyond pocket selects the large icy landmark");
    for (std::size_t i = 0; i < entities.size(); ++i) {
        if (i != 4) expect(!entities[i].visible && !entities[i].selectable,
                           "ordinary sector is hidden after crossing");
    }
}

void testAnomalyRecordsHorizonAndReversibleGeometry() {
    auto entities = makeEntities();
    WorldState world{};
    world.entities = entities;
    InputFrame input{};
    HudFrame hud{};
    resetAnomaly();
    world.selectedTargetIndex = 0;
    anomalyStep(world, input, hud, 0.0f);
    expect(world.selectedTargetIndex == 6, "stock Qinghe target is replaced by actionable near gate");
    expect(entities[6].visible && entities[7].visible, "two-bit far gate is inside signal horizon");
    expect(near(distance(entities[6].position, entities[7].position), 160.0f),
           "D=2 independent records map to 160u");
    expect(entities[0].visible, "ordinary stations remain visible");
    world.ship.position = entities[0].position;
    world.selectedTargetIndex = 0;
    setPressed(input, Action::Scan);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.line1 == "站点不属此对；只采两侧折界的回波。",
           "unsupported station scan gets actionable feedback");
    world.selectedTargetIndex = 7;
    clearPressed(input);
    anomalyStep(world, input, hud, 0.0f);
    expect(world.selectedTargetIndex == 7, "player target remains untouched after first mode tick");

    world.ship.position = entities[6].position;
    world.selectedTargetIndex = 6;
    setPressed(input, Action::Option3);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "2 bit", "violet cannot be written before it is carried");

    clearPressed(input);
    anomalyStep(world, input, hud, 12.0f);
    expect(!entities[7].visible && hud.rows[0].value == ">2 bit·失联",
           "new remote private bit crosses the 2-bit horizon");
    anomalyStep(world, input, hud, 4.0f);
    expect(entities[7].visible && hud.rows[0].value == "2 bit",
           "erasure restores the old echo and distance");

    world.ship.position = offset(entities[7].position, 24.0f, 0, 0);
    world.selectedTargetIndex = 7;
    setPressed(input, Action::Scan);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[4].value == "紫", "sampling far end carries its violet record");
    expect(entities[7].label == "远侧私记·紫", "far-only violet is labeled private while known");

    world.ship.position = offset(entities[6].position, 24.01f, 0, 0);
    world.selectedTargetIndex = 6;
    setPressed(input, Action::Option2);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "2 bit", "near edit outside 24u is rejected");

    world.ship.position = offset(entities[6].position, 24.0f, 0, 0);
    setPressed(input, Action::Option1);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "2 bit", "duplicate shared red record does not change distance");
    expect(near(distance(entities[6].position, entities[7].position), 160.0f),
           "duplicate leaves the edge length unchanged");

    setPressed(input, Action::Option2);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "1 bit" &&
           near(distance(entities[6].position, entities[7].position), 80.0f),
           "erasing near-only amber contracts the edge by one bit");
    setPressed(input, Action::Option2);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "2 bit" &&
           near(distance(entities[6].position, entities[7].position), 160.0f),
           "restoring amber reversibly expands the edge");

    setPressed(input, Action::Option3);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "1 bit", "copying the far-only violet record reduces D");
    expect(entities[6].label == "近侧私记·琥珀" && entities[7].label == "远侧折界",
           "shared violet is not mislabeled private at either end");
    setPressed(input, Action::Option2);
    anomalyStep(world, input, hud, 0.0f);
    expect(hud.rows[0].value == "0 bit" && entities[6].visible && !entities[7].visible,
           "equal records merge to one visible zero-distance gate");
    expect(entities[6].label == "合并门·共持", "merged gate label does not claim a private violet");
    expect(near(distance(entities[6].position, entities[7].position), 0.0f),
           "zero information distance overlaps the hidden duplicate marker");
    expect(!world.beyond, "zero distance is not a crossing by itself");

    world.ship.position = offset(entities[6].position, 30.01f, 0, 0);
    world.selectedTargetIndex = 6;
    setPressed(input, Action::Interact);
    anomalyStep(world, input, hud, 0.0f);
    expect(!world.beyond, "zero-distance gate still requires 30u interaction range");

    clearPressed(input);
    anomalyStep(world, input, hud, 8.0f);
    anomalyStep(world, input, hud, 12.0f);
    expect(hud.rows[0].value == "1 bit" && entities[7].visible,
           "timed far-only record temporarily separates the solved gates");
    anomalyStep(world, input, hud, 4.0f);
    expect(hud.rows[0].value == "0 bit" && !entities[7].visible,
           "pulse erasure restores the zero-distance passage window");

    world.ship.position = offset(entities[6].position, 30.0f, 0, 0);
    world.selectedTargetIndex = 6;
    world.ship.assist = true;
    world.ship.velocity = {2, 0, -4};
    world.ship.pitch = 0.4f;
    setPressed(input, Action::Interact);
    anomalyStep(world, input, hud, 0.0f);
    expect(world.beyond, "the zero-distance window can be crossed");
    expect(!world.ship.assist && world.ship.velocity.x == 0.0f && world.ship.pitch == 0.0f,
           "beyond landing releases approach assist and stops rotation");
    expect(world.selectedTargetIndex == 4 && entities[4].visible && entities[4].radius == 14.0f,
           "anomaly crossing reaches the same beyond-pocket landmark");
    for (std::size_t i = 0; i < entities.size(); ++i) {
        if (i != 4) expect(!entities[i].visible && !entities[i].selectable,
                           "ordinary sector is hidden after anomaly crossing");
    }
}

} // namespace

int main() {
    testExploreUsesMeasuredEchoesAndRejectsWrongHypotheses();
    testAnomalyRecordsHorizonAndReversibleGeometry();
}
