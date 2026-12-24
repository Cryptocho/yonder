#include "game.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace yonder {
namespace {

enum Resource : std::size_t { Food, Ore, Knowledge, ResourceCount };
enum class Policy : std::uint8_t { Food, Ore, Knowledge };

constexpr std::size_t kCivilizationCount = 4;
constexpr std::array<std::string_view, kCivilizationCount> kStationIds{
    kEntityQinghe, kEntityGravel, kEntityEmber, kEntityFarLamp
};
constexpr std::array<std::string_view, kCivilizationCount> kNames{"青穗", "砾港", "烬环", "远灯"};
constexpr std::array<std::string_view, 3> kPolicyNames{"粮食", "矿石", "知识"};
constexpr std::array<float, 3> kShipmentAmounts{6.0f, 5.0f, 4.0f};

struct Civilization {
    float population{};
    float food{};
    float ore{};
    float knowledge{};
    float technology{};
    float foodProduction{};
    float foodNeed{};
    float oreProduction{};
    float oreNeed{};
    float knowledgeProduction{};
};

struct Simulation {
    std::array<Civilization, kCivilizationCount> civilizations{};
    int seconds{};
    int autonomousClock{};
    int migrationClock{};
    int researchClock{};
    int autonomousFrom{0};
    int autonomousTo{1};
};

struct Route {
    bool active{};
    int from{-1};
    int to{-1};
    Policy policy{Policy::Food};
    int shipments{};
    float clock{};
    bool stalled{};
};

struct LivingState {
    Simulation current{};
    Simulation baseline{};
    Route route{};
    std::array<Convoy, 2> convoys{};
    std::array<std::string, 3> history{};
    std::array<HudRow, 8> rows{};
    std::array<std::string, 8> rowValues{};
    std::string line1;
    std::string line2;
    int pendingEndpoint{-1};
    int selectedPolicy{};
    int timeScaleIndex{};
    float accumulator{};
    float simulationSeconds{};
    float comparisonSeconds{120.0f};
    float observationGoalSeconds{180.0f};
    bool comparisonCaptured{};
    bool complete{};
};

LivingState gLiving;
bool gLivingInitialized{};

[[nodiscard]] int stationOrder(std::string_view id) {
    for (std::size_t i = 0; i < kCivilizationCount; ++i) {
        if (id == kStationIds[i]) return static_cast<int>(i);
    }
    return -1;
}

void initializeSimulation(Simulation& simulation) {
    simulation = {};
    simulation.civilizations = {{
        Civilization{78, 88, 20, 18, 1.2f, 0.98f, 0.68f, 0.25f, 0.30f, 0.16f},
        Civilization{96, 18, 50, 8, 0.8f, 0.30f, 0.70f, 0.90f, 0.25f, 0.08f},
        Civilization{70, 38, 18, 48, 2.4f, 0.38f, 0.60f, 0.18f, 0.35f, 0.32f},
        Civilization{62, 55, 35, 24, 1.6f, 0.68f, 0.55f, 0.35f, 0.28f, 0.20f},
    }};
}

[[nodiscard]] float clampStock(float stock) {
    return std::clamp(stock, 0.0f, 99.0f);
}

[[nodiscard]] float& resource(Civilization& civilization, Resource kind) {
    if (kind == Food) return civilization.food;
    if (kind == Ore) return civilization.ore;
    return civilization.knowledge;
}

[[nodiscard]] float resource(const Civilization& civilization, Resource kind) {
    if (kind == Food) return civilization.food;
    if (kind == Ore) return civilization.ore;
    return civilization.knowledge;
}

[[nodiscard]] std::string formatDelta(float delta) {
    const int amount = static_cast<int>(std::lround(delta));
    return amount > 0 ? "+" + std::to_string(amount) : std::to_string(amount);
}

[[nodiscard]] std::string formatTech(float technology) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << technology;
    return out.str();
}

void record(std::string event) {
    gLiving.history[2] = std::move(gLiving.history[1]);
    gLiving.history[1] = std::move(gLiving.history[0]);
    gLiving.history[0] = std::move(event);
}

[[nodiscard]] Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Vec3 subtract(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Vec3 scale(Vec3 value, float factor) { return {value.x * factor, value.y * factor, value.z * factor}; }

[[nodiscard]] Vec3 unit(Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length < 0.001f) return {0.0f, 0.0f, -1.0f};
    return scale(value, 1.0f / length);
}

[[nodiscard]] float distanceBetween(Vec3 a, Vec3 b) {
    const Vec3 delta = subtract(a, b);
    return std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
}

[[nodiscard]] std::array<int, kCivilizationCount> stationEntities(const WorldState& world) {
    std::array<int, kCivilizationCount> result{-1, -1, -1, -1};
    for (std::size_t entityIndex = 0; entityIndex < world.entities.size(); ++entityIndex) {
        const int index = stationOrder(world.entities[entityIndex].id);
        if (index >= 0) result[static_cast<std::size_t>(index)] = static_cast<int>(entityIndex);
    }
    return result;
}

void configureStations(WorldState& world) {
    for (auto& entity : world.entities) {
        const int index = stationOrder(entity.id);
        if (index < 0) continue;
        entity.kind = EntityKind::Station;
        entity.label = kNames[static_cast<std::size_t>(index)];
        entity.visible = true;
        entity.selectable = true;
        entity.velocity = {};
    }
}

[[nodiscard]] int nearestDock(const WorldState& world, const std::array<int, kCivilizationCount>& stations) {
    float shortest = kDockingRangeUnits;
    int nearest = -1;
    for (std::size_t station = 0; station < kCivilizationCount; ++station) {
        const int index = stations[station];
        if (index < 0 || static_cast<std::size_t>(index) >= world.entities.size()) continue;
        const float distance = distanceBetween(world.ship.position, world.entities[static_cast<std::size_t>(index)].position);
        if (distance <= shortest) {
            shortest = distance;
            nearest = static_cast<int>(station);
        }
    }
    return nearest;
}

[[nodiscard]] std::string_view civName(int index) {
    if (index < 0 || index >= static_cast<int>(kCivilizationCount)) return "未锁定";
    return kNames[static_cast<std::size_t>(index)];
}

[[nodiscard]] std::string_view policyName(Policy policy) {
    return kPolicyNames[static_cast<std::size_t>(policy)];
}

[[nodiscard]] int transferSource(const Simulation& simulation, int a, int b, Policy policy) {
    const auto& first = simulation.civilizations[static_cast<std::size_t>(a)];
    const auto& second = simulation.civilizations[static_cast<std::size_t>(b)];
    if (policy == Policy::Knowledge) {
        const float firstScore = first.knowledge + 12.0f * first.technology;
        const float secondScore = second.knowledge + 12.0f * second.technology;
        return firstScore >= secondScore ? a : b;
    }
    const Resource kind = policy == Policy::Food ? Food : Ore;
    return resource(first, kind) >= resource(second, kind) ? a : b;
}

[[nodiscard]] float transfer(Simulation& simulation, int from, int to, Resource kind, float amount) {
    auto& source = resource(simulation.civilizations[static_cast<std::size_t>(from)], kind);
    auto& destination = resource(simulation.civilizations[static_cast<std::size_t>(to)], kind);
    const float sent = std::min(amount, std::max(0.0f, source - 8.0f));
    source -= sent;
    destination = clampStock(destination + sent);
    return sent;
}

bool autonomousTrade(Simulation& simulation, bool writeHistory) {
    int source = 0;
    int destination = 1;
    float highestFood = -1.0f;
    float lowestFood = 1000.0f;
    for (int i = 0; i < static_cast<int>(kCivilizationCount); ++i) {
        const float food = simulation.civilizations[static_cast<std::size_t>(i)].food;
        if (food > highestFood) {
            highestFood = food;
            source = i;
        }
        if (food < lowestFood) {
            lowestFood = food;
            destination = i;
        }
    }
    simulation.autonomousFrom = source;
    simulation.autonomousTo = destination;
    const float sent = transfer(simulation, source, destination, Food, 3.0f);
    if (writeHistory && sent > 0.0f) {
        record("自治 " + std::string(civName(source)) + "→" + std::string(civName(destination)) +
               " 粮+" + std::to_string(static_cast<int>(sent)));
    }
    return sent > 0.0f;
}

void migratePopulation(Simulation& simulation, const WorldState& world, bool writeHistory) {
    const auto stations = stationEntities(world);
    for (int from = 0; from < static_cast<int>(kCivilizationCount); ++from) {
        auto& source = simulation.civilizations[static_cast<std::size_t>(from)];
        if (source.food >= 12.0f || source.population < 25.0f) continue;
        int destination = -1;
        float bestDistance = 1.0e9f;
        const int sourceEntity = stations[static_cast<std::size_t>(from)];
        if (sourceEntity < 0 || static_cast<std::size_t>(sourceEntity) >= world.entities.size()) continue;
        const Vec3 sourcePosition = world.entities[static_cast<std::size_t>(sourceEntity)].position;
        for (int to = 0; to < static_cast<int>(kCivilizationCount); ++to) {
            if (to == from) continue;
            const auto& candidate = simulation.civilizations[static_cast<std::size_t>(to)];
            if (candidate.food < 36.0f || candidate.population > 115.0f) continue;
            const int destinationEntity = stations[static_cast<std::size_t>(to)];
            if (destinationEntity < 0 || static_cast<std::size_t>(destinationEntity) >= world.entities.size()) continue;
            const float distance = distanceBetween(sourcePosition,
                world.entities[static_cast<std::size_t>(destinationEntity)].position);
            if (distance < bestDistance) {
                bestDistance = distance;
                destination = to;
            }
        }
        if (destination < 0) continue;
        constexpr float migrants = 2.0f;
        source.population -= migrants;
        simulation.civilizations[static_cast<std::size_t>(destination)].population += migrants;
        if (writeHistory) {
            record("迁徙 " + std::string(civName(from)) + "→" + std::string(civName(destination)) + " 2人");
        }
    }
}

void advanceResearch(Simulation& simulation, bool writeHistory) {
    for (std::size_t index = 0; index < kCivilizationCount; ++index) {
        auto& civ = simulation.civilizations[index];
        if (civ.knowledge < 3.0f) continue;
        const float previous = civ.technology;
        civ.knowledge -= 2.0f;
        civ.technology = std::min(9.9f, civ.technology + 0.05f);
        if (writeHistory && civ.technology - previous > 0.04f) {
            record("技术 " + std::string(kNames[index]) + "→" + formatTech(civ.technology));
        }
    }
}

bool stepSimulation(Simulation& simulation, const WorldState& world, bool writeHistory) {
    bool shipped = false;
    ++simulation.seconds;
    for (auto& civ : simulation.civilizations) {
        civ.food = clampStock(civ.food + civ.foodProduction - civ.foodNeed);
        civ.ore = clampStock(civ.ore + civ.oreProduction - civ.oreNeed);
        civ.knowledge = clampStock(civ.knowledge + civ.knowledgeProduction);
    }
    if (++simulation.autonomousClock >= 18) {
        simulation.autonomousClock = 0;
        shipped = autonomousTrade(simulation, writeHistory);
    }
    if (++simulation.migrationClock >= 24) {
        simulation.migrationClock = 0;
        migratePopulation(simulation, world, writeHistory);
    }
    if (++simulation.researchClock >= 30) {
        simulation.researchClock = 0;
        advanceResearch(simulation, writeHistory);
    }
    return shipped;
}

void openOrReplaceRoute(int endpoint) {
    if (gLiving.pendingEndpoint < 0) {
        gLiving.pendingEndpoint = endpoint;
        record(std::string(civName(endpoint)) + "设为起点；飞至另一港按Enter连线。");
        return;
    }
    if (gLiving.pendingEndpoint == endpoint) {
        gLiving.pendingEndpoint = -1;
        record(std::string("已取消") + std::string(civName(endpoint)) + "起点，可重选两港。");
        return;
    }
    const int a = gLiving.pendingEndpoint;
    const int b = endpoint;
    const Policy policy = static_cast<Policy>(gLiving.selectedPolicy);
    const int source = transferSource(gLiving.current, a, b, policy);
    const int destination = source == a ? b : a;
    const bool replacing = gLiving.route.active;
    gLiving.route = {true, source, destination, policy, 0, 0.0f, false};
    gLiving.pendingEndpoint = -1;
    record(std::string(replacing ? "改线 " : "新线 ") + std::string(civName(source)) + "→" +
           std::string(civName(destination)) + " " + std::string(policyName(policy)) + "路已开");
}

void deliverPlayerShipment() {
    auto& route = gLiving.route;
    if (!route.active || route.from < 0 || route.to < 0) return;
    const Policy policy = route.policy;
    const Resource kind = policy == Policy::Food ? Food : policy == Policy::Ore ? Ore : Knowledge;
    const float amount = kShipmentAmounts[static_cast<std::size_t>(policy)];
    const float sent = transfer(gLiving.current, route.from, route.to, kind, amount);
    if (sent < amount * 0.5f) {
        if (!route.stalled) {
            record(std::string(civName(route.from)) + "库存低，" + std::string(policyName(policy)) + "船待命");
            route.stalled = true;
        }
        return;
    }
    route.stalled = false;
    ++route.shipments;
    std::string event = "航路 " + std::string(civName(route.from)) + "→" +
                        std::string(civName(route.to)) + " " + std::string(policyName(policy)) +
                        "+" + std::to_string(static_cast<int>(sent));
    if (policy == Policy::Knowledge) {
        auto& destination = gLiving.current.civilizations[static_cast<std::size_t>(route.to)];
        const float oldTech = destination.technology;
        if (destination.knowledge >= 3.0f) {
            destination.knowledge -= 2.0f;
            destination.technology = std::min(9.9f, destination.technology + 0.12f);
        }
        if (destination.technology > oldTech) event += " 技+" + formatTech(destination.technology - oldTech);
    } else if (policy == Policy::Ore) {
        auto& destination = gLiving.current.civilizations[static_cast<std::size_t>(route.to)];
        if (destination.ore >= 24.0f) {
            destination.technology = std::min(9.9f, destination.technology + 0.04f);
            event += " 科研+0.04";
        }
    } else {
        const auto& destination = gLiving.current.civilizations[static_cast<std::size_t>(route.to)];
        if (destination.food >= 12.0f) event += " 外迁停";
    }
    record(std::move(event));
}

[[nodiscard]] Convoy convoyBetween(const WorldState& world,
                                    const std::array<int, kCivilizationCount>& stations,
                                    int from, int to, float progress) {
    if (from < 0 || from >= static_cast<int>(kCivilizationCount) ||
        to < 0 || to >= static_cast<int>(kCivilizationCount)) return {};
    const int fromIndex = stations[static_cast<std::size_t>(from)];
    const int toIndex = stations[static_cast<std::size_t>(to)];
    if (fromIndex < 0 || toIndex < 0 || static_cast<std::size_t>(fromIndex) >= world.entities.size() ||
        static_cast<std::size_t>(toIndex) >= world.entities.size()) return {};
    const Vec3 start = world.entities[static_cast<std::size_t>(fromIndex)].position;
    const Vec3 finish = world.entities[static_cast<std::size_t>(toIndex)].position;
    const Vec3 direction = unit(subtract(finish, start));
    const Vec3 position = add(start, scale(subtract(finish, start), std::clamp(progress, 0.0f, 1.0f)));
    return {position, direction};
}

void updateConvoys(WorldState& world, const std::array<int, kCivilizationCount>& stations) {
    const float baselinePhase = std::fmod(gLiving.simulationSeconds / 18.0f, 1.0f);
    const int autoFrom = gLiving.current.autonomousFrom;
    const int autoTo = gLiving.current.autonomousTo;
    gLiving.convoys[0] = convoyBetween(world, stations, autoFrom, autoTo, baselinePhase);
    if (gLiving.route.active) {
        const float routePhase = std::fmod(gLiving.route.clock / 8.0f, 1.0f);
        gLiving.convoys[1] = convoyBetween(world, stations, gLiving.route.from, gLiving.route.to, routePhase);
    } else {
        const float secondPhase = std::fmod(gLiving.simulationSeconds / 25.0f + 0.28f, 1.0f);
        gLiving.convoys[1] = convoyBetween(world, stations, 2, 3, secondPhase);
    }
    world.convoys = std::span<const Convoy>(gLiving.convoys.data(), gLiving.convoys.size());
}

void updateStationActivity(WorldState& world, const std::array<int, kCivilizationCount>& stations) {
    for (std::size_t index = 0; index < kCivilizationCount; ++index) {
        const int entityIndex = stations[index];
        if (entityIndex < 0 || static_cast<std::size_t>(entityIndex) >= world.entities.size()) continue;
        const auto& civ = gLiving.current.civilizations[index];
        const bool linked = gLiving.route.active && (gLiving.route.from == static_cast<int>(index) ||
                                                       gLiving.route.to == static_cast<int>(index));
        const float foodLight = std::clamp(civ.food / 100.0f, 0.0f, 1.0f) * 0.22f;
        const float techLight = std::clamp(civ.technology / 8.0f, 0.0f, 1.0f) * 0.12f;
        world.entities[static_cast<std::size_t>(entityIndex)].activity =
            std::clamp(0.08f + foodLight + techLight + (linked ? 0.18f : 0.0f), 0.06f, 0.58f);
    }
}

[[nodiscard]] std::string routeDescription() {
    if (gLiving.pendingEndpoint >= 0) {
        return std::string(gLiving.route.active ? "改线首站 " : "首站 ") +
               std::string(civName(gLiving.pendingEndpoint));
    }
    if (!gLiving.route.active) return "未连接";
    const auto policy = gLiving.route.policy;
    return std::string(civName(gLiving.route.from)) + "→" + std::string(civName(gLiving.route.to)) +
           " " + std::string(policyName(policy)) + " 已运" + std::to_string(gLiving.route.shipments) + "趟";
}

void buildRows() {
    gLiving.rowValues[0] = routeDescription();
    gLiving.rows[0] = {"航廊", gLiving.rowValues[0]};
    for (std::size_t index = 0; index < kCivilizationCount; ++index) {
        const auto& civ = gLiving.current.civilizations[index];
        const auto& baseline = gLiving.baseline.civilizations[index];
        auto& value = gLiving.rowValues[index + 1];
        value = "人" + std::to_string(static_cast<int>(std::lround(civ.population)));
        const float populationDelta = civ.population - baseline.population;
        if (std::lround(populationDelta) != 0) value += "(" + formatDelta(populationDelta) + ")";
        value += "\t粮" + std::to_string(static_cast<int>(std::lround(civ.food))) +
                 "\t矿" + std::to_string(static_cast<int>(std::lround(civ.ore))) +
                 "\t科" + formatTech(civ.technology);
        gLiving.rows[index + 1] = {kNames[index], value};
    }
    for (std::size_t index = 0; index < gLiving.history.size(); ++index) {
        gLiving.rowValues[index + 5] = gLiving.history[index].empty() ? "等待新的因果变化" : gLiving.history[index];
        gLiving.rows[index + 5] = {"记录", gLiving.rowValues[index + 5]};
    }
}

[[nodiscard]] std::string routeOutcome() {
    if (!gLiving.route.active) {
        if (gLiving.pendingEndpoint >= 0) {
            return std::string("首站") + std::string(civName(gLiving.pendingEndpoint)) +
                   "已选；另一港按Enter连线。";
        }
        return "人口括号=无干预差；在本站按Enter设起点。";
    }
    if (gLiving.pendingEndpoint >= 0) {
        return std::string("旧线继续；改线首站") + std::string(civName(gLiving.pendingEndpoint)) +
               "，另一港按Enter。";
    }
    if (gLiving.route.shipments == 0) return "新航路已开；首船约8秒后发出。";

    const auto& destination = gLiving.current.civilizations[static_cast<std::size_t>(gLiving.route.to)];
    const auto& baseline = gLiving.baseline.civilizations[static_cast<std::size_t>(gLiving.route.to)];
    const std::string count = std::to_string(gLiving.route.shipments);
    const std::string_view name = civName(gLiving.route.to);
    if (gLiving.route.policy == Policy::Food) {
        const int delta = static_cast<int>(std::lround(destination.population - baseline.population));
        return "粮路" + count + "趟：" + std::string(name) + "粮" +
               std::to_string(static_cast<int>(std::lround(destination.food))) +
               (delta == 0 ? "，人口与基线相同" : "，人口差" + formatDelta(destination.population - baseline.population) + "(无干预)");
    }
    if (gLiving.route.policy == Policy::Ore) {
        return "矿路" + count + "趟：" + std::string(name) + "矿" +
               std::to_string(static_cast<int>(std::lround(destination.ore))) + " 科" +
               formatTech(destination.technology);
    }
    return "知路" + count + "趟：" + std::string(name) + "科" + formatTech(destination.technology) +
           "(无干预" + formatTech(baseline.technology) + ")";
}

} // namespace

void resetLiving() {
    gLiving = LivingState{};
    initializeSimulation(gLiving.current);
    gLiving.baseline = gLiving.current;
    gLiving.history = {{"自治贸易正在运转", "砾港粮储偏低，人口会响应长期缺口", "飞到两座星港并按Enter连线"}};
    gLivingInitialized = true;
}

void updateLiving(ModeContext& context) {
    if (!gLivingInitialized) resetLiving();
    auto& world = context.world;
    const auto& input = context.input;
    auto& hud = context.hud;
    if (input.wasPressed(Action::Restart)) resetLiving();

    configureStations(world);
    world.ship.hullScale = 1.0f;
    world.ship.thrustMultiplier = 1.0f;
    const auto stations = stationEntities(world);
    const int docked = nearestDock(world, stations);
    auto& feedback = context.feedback;
    feedback = {.docked = docked};
    const int previousPolicy = gLiving.selectedPolicy;
    if (input.wasPressed(Action::Option1)) gLiving.selectedPolicy = 0;
    if (input.wasPressed(Action::Option2)) gLiving.selectedPolicy = 1;
    if (input.wasPressed(Action::Option3)) gLiving.selectedPolicy = 2;
    if (input.wasPressed(Action::Scan)) gLiving.timeScaleIndex = (gLiving.timeScaleIndex + 1) % 3;
    if (input.wasPressed(Action::Scan) || previousPolicy != gLiving.selectedPolicy)
        feedback.action = Cue::Select;
    if (input.wasPressed(Action::Interact)) {
        if (docked < 0) {
            feedback.action = Cue::Reject;
            record("飞近一座星港至30单位内，才能设定航路。");
        } else {
            feedback.action = gLiving.pendingEndpoint < 0 ? Cue::Lock :
                              gLiving.pendingEndpoint == docked ? Cue::Select : Cue::Accept;
            openOrReplaceRoute(docked);
        }
    }

    constexpr std::array<float, 3> timeScales{1.0f, 3.0f, 0.0f};
    const float timeScale = timeScales[static_cast<std::size_t>(gLiving.timeScaleIndex)];
    const float scaledDt = std::max(0.0f, context.dt) * timeScale;
    gLiving.accumulator += scaledDt;
    gLiving.simulationSeconds += scaledDt;
    while (gLiving.accumulator >= 1.0f) {
        gLiving.accumulator -= 1.0f;
        stepSimulation(gLiving.baseline, world, false);
        if (stepSimulation(gLiving.current, world, true)) {
            feedback.event = Cue::Cargo;
            feedback.autonomous = true;
        }
        if (gLiving.route.active) {
            gLiving.route.clock += 1.0f;
            if (gLiving.route.clock >= 8.0f) {
                gLiving.route.clock -= 8.0f;
                const bool stalled = gLiving.route.stalled;
                deliverPlayerShipment();
                if (!gLiving.route.stalled) {
                    feedback.event = Cue::Cargo;
                    feedback.autonomous = false;
                } else if (!stalled) {
                    feedback.event = Cue::Reject;
                }
            }
        }
    }

    if (!gLiving.comparisonCaptured &&
        gLiving.current.seconds >= static_cast<int>(gLiving.comparisonSeconds)) {
        const auto& before = gLiving.baseline.civilizations[1];
        const auto& after = gLiving.current.civilizations[1];
        record("砾港人" + std::to_string(static_cast<int>(std::lround(after.population))) +
               "/基线" + std::to_string(static_cast<int>(std::lround(before.population))));
        gLiving.comparisonCaptured = true;
    }
    if (!gLiving.complete && gLiving.current.seconds >= static_cast<int>(gLiving.observationGoalSeconds)) {
        gLiving.complete = true;
        record("三分钟观察窗完成；可换策略再看一轮。");
    }

    updateStationActivity(world, stations);
    updateConvoys(world, stations);
    buildRows();
    const int seconds = gLiving.current.seconds;
    std::ostringstream status;
    status << "世界 " << std::setfill('0') << std::setw(2) << seconds / 60 << ':' << std::setw(2) << seconds % 60
           << " | " << (timeScale == 0.0f ? "暂停" : timeScale == 3.0f ? "3×" : "1×")
           << " | 策略 " << policyName(static_cast<Policy>(gLiving.selectedPolicy));
    gLiving.line1 = status.str();
    gLiving.line2 = routeOutcome();

    static constexpr std::array<std::string_view, 2> hints{
        "1粮路 · 2矿路 · 3知识路 · Enter连站 · X速度",
        "人口括号=相对无干预基线差",
    };
    hud.mode = Mode::Living;
    hud.title = {};
    hud.line1 = gLiving.line1;
    hud.line2 = gLiving.line2;
    hud.rows = gLiving.rows;
    hud.hints = hints;
    hud.progress = gLiving.complete ? 1.0f : std::clamp(static_cast<float>(seconds) / gLiving.observationGoalSeconds, 0.0f, 1.0f);
}

} // namespace yonder
