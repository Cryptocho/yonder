#include "game.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace yonder {
namespace {

enum Good : std::size_t { Food, Ore, Cells, GoodCount };
enum class BayType : std::uint8_t { None, General, Cold };
constexpr std::array<std::string_view, GoodCount> kGoodNames{"粮食", "矿石", "电芯"};
constexpr std::array<std::string_view, 4> kStationIds{
    kEntityQinghe, kEntityGravel, kEntityEmber, kEntityFarLamp
};
constexpr std::array<std::string_view, 4> kStationNames{"青穗", "砾港", "烬环", "远灯"};
constexpr std::size_t kMarketCount = 4;
constexpr int kProfitGoal = 600;
constexpr int kBaseCapacity = 6;
constexpr int kExpandedCapacity = 9;

struct Market {
    std::array<int, GoodCount> basePrice{};
    std::array<int, GoodCount> stock{};
    std::array<int, GoodCount> targetStock{};
    std::array<int, GoodCount> production{};
    std::array<int, GoodCount> consumption{};
};

struct TradeState {
    std::array<Market, kMarketCount> markets{};
    std::array<int, GoodCount> cargo{};
    std::array<int, GoodCount> cargoCost{};
    std::array<HudRow, 8> rows{};
    std::array<std::string, 8> rowValues{};
    std::string line1;
    std::string line2;
    std::string message{"四港供需不同；选货、看价，飞往更好的买卖点。"};
    int credits{160};
    int profit{};
    int selectedRefit{}; // 0 = general bay, 1 = cold bay, 2 = vector nozzles
    std::size_t selectedGood{Food};
    BayType bay{BayType::None};
    float clock{};
    float messageClock{8.0f};
    bool engineRefit{};
    bool complete{};
};

TradeState gTrade;
bool gTradeInitialized{};

void initializeMarkets() {
    // The three commodities have different exporters; far-lamp is a broad importer.
    gTrade.markets = {{
        Market{{5, 13, 12}, {24, 8, 11}, {12, 12, 12}, {3, 0, 0}, {2, 1, 1}},
        Market{{13, 6, 13}, {8, 23, 9}, {12, 12, 12}, {0, 3, 0}, {2, 1, 1}},
        Market{{11, 13, 6}, {9, 10, 23}, {12, 12, 12}, {0, 0, 3}, {2, 1, 1}},
        Market{{15, 12, 14}, {7, 10, 8}, {12, 12, 12}, {0, 0, 0}, {1, 1, 1}},
    }};
}

[[nodiscard]] int stationOrder(std::string_view id) {
    for (std::size_t i = 0; i < kMarketCount; ++i) {
        if (id == kStationIds[i]) return static_cast<int>(i);
    }
    return -1;
}

void configureStations(WorldState& world) {
    for (auto& entity : world.entities) {
        const int index = stationOrder(entity.id);
        if (index < 0) continue;
        entity.kind = EntityKind::Station;
        entity.label = kStationNames[static_cast<std::size_t>(index)];
        entity.visible = true;
        entity.selectable = true;
        entity.velocity = {};
    }
}

[[nodiscard]] int capacityUsed() {
    return gTrade.cargo[Food] + gTrade.cargo[Ore] + gTrade.cargo[Cells];
}

[[nodiscard]] int cargoLimit() {
    if (gTrade.bay == BayType::General) return kExpandedCapacity;
    if (gTrade.bay == BayType::Cold) return kBaseCapacity + std::min(gTrade.cargo[Food], 3);
    return kBaseCapacity;
}

[[nodiscard]] int cargoLimitAfterLoading(std::size_t good) {
    if (gTrade.bay == BayType::Cold && good == Food && gTrade.cargo[Food] < 3) {
        return kBaseCapacity + std::min(gTrade.cargo[Food] + 1, 3);
    }
    return cargoLimit();
}

[[nodiscard]] int quote(const Market& market, std::size_t good) {
    const int pressure = (market.targetStock[good] - market.stock[good]) / 4;
    return std::clamp(market.basePrice[good] + pressure, 2, 40);
}

[[nodiscard]] int buyPrice(const Market& market, std::size_t good) {
    return quote(market, good) + 1;
}

[[nodiscard]] int sellPrice(const Market& market, std::size_t good) {
    const int coldBonus = gTrade.bay == BayType::Cold && good == Food ? 1 : 0;
    return std::max(1, quote(market, good) - 1) + coldBonus;
}

[[nodiscard]] std::array<int, kMarketCount> stationIndices(const WorldState& world) {
    std::array<int, kMarketCount> stations{-1, -1, -1, -1};
    for (std::size_t i = 0; i < world.entities.size(); ++i) {
        const int order = stationOrder(world.entities[i].id);
        if (order >= 0) stations[static_cast<std::size_t>(order)] = static_cast<int>(i);
    }
    return stations;
}

[[nodiscard]] int marketForEntity(int entityIndex, const std::array<int, kMarketCount>& stations) {
    for (int market = 0; market < static_cast<int>(kMarketCount); ++market) {
        if (stations[static_cast<std::size_t>(market)] == entityIndex) return market;
    }
    return -1;
}

[[nodiscard]] float distanceBetween(Vec3 a, Vec3 b) {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

struct DockInfo {
    int dockedMarket{-1};
    int selectedMarket{-1};
    int nearestMarket{-1};
    float nearestDistance{1.0e9f};
    std::array<int, kMarketCount> stationEntities{-1, -1, -1, -1};
};

[[nodiscard]] DockInfo inspectDock(const WorldState& world) {
    DockInfo info;
    info.stationEntities = stationIndices(world);
    for (int market = 0; market < static_cast<int>(kMarketCount); ++market) {
        const int entityIndex = info.stationEntities[static_cast<std::size_t>(market)];
        if (entityIndex < 0 || static_cast<std::size_t>(entityIndex) >= world.entities.size()) continue;
        const auto& entity = world.entities[static_cast<std::size_t>(entityIndex)];
        const float distance = distanceBetween(world.ship.position, entity.position);
        if (distance < info.nearestDistance) {
            info.nearestDistance = distance;
            info.nearestMarket = market;
        }
        if (distance <= kDockingRangeUnits) info.dockedMarket = market;
    }
    if (world.selectedTargetIndex >= 0) {
        info.selectedMarket = marketForEntity(world.selectedTargetIndex, info.stationEntities);
    }
    return info;
}

[[nodiscard]] std::string_view marketName(const WorldState& world, const DockInfo& dock, int market) {
    if (market >= 0 && market < static_cast<int>(kMarketCount) &&
        dock.stationEntities[static_cast<std::size_t>(market)] >= 0) {
        const int entityIndex = dock.stationEntities[static_cast<std::size_t>(market)];
        const auto label = world.entities[static_cast<std::size_t>(entityIndex)].label;
        if (!label.empty()) return label;
    }
    if (market >= 0 && market < static_cast<int>(kMarketCount)) return kStationNames[static_cast<std::size_t>(market)];
    return "未锁定星港";
}

void setMessage(std::string message) {
    gTrade.message = std::move(message);
    gTrade.messageClock = 4.0f;
}

void advanceMarkets(float dt) {
    gTrade.clock += std::max(0.0f, dt);
    constexpr float kMarketPeriod = 9.0f;
    while (gTrade.clock >= kMarketPeriod) {
        gTrade.clock -= kMarketPeriod;
        for (auto& market : gTrade.markets) {
            for (std::size_t good = 0; good < GoodCount; ++good) {
                market.stock[good] = std::clamp(market.stock[good] + market.production[good] - market.consumption[good], 0, 32);
            }
        }
    }
}

void buyAt(int marketIndex) {
    if (marketIndex < 0 || marketIndex >= static_cast<int>(kMarketCount)) return;
    const std::size_t good = gTrade.selectedGood;
    auto& market = gTrade.markets[static_cast<std::size_t>(marketIndex)];
    int bought = 0;
    int cost = 0;
    while (bought < 3 && market.stock[good] > 0 && capacityUsed() < cargoLimitAfterLoading(good)) {
        const int price = buyPrice(market, good);
        if (gTrade.credits < price) break;
        gTrade.credits -= price;
        cost += price;
        --market.stock[good];
        ++gTrade.cargo[good];
        ++bought;
    }
    if (bought == 0) {
        if (capacityUsed() >= cargoLimitAfterLoading(good)) setMessage("该货舱位已满；可卖货或更换货类。");
        else if (market.stock[good] <= 0) setMessage("本港该货断供；选另一站或等待补货。");
        else setMessage("信用不足；先卖舱货，保留周转资金。");
        return;
    }
    gTrade.cargoCost[good] += cost;
    setMessage(std::string(kStationNames[static_cast<std::size_t>(marketIndex)]) + "装货" +
               std::to_string(bought) + "份" + std::string(kGoodNames[good]) + "，成本" + std::to_string(cost) + "。");
}

void sellAt(int marketIndex) {
    if (marketIndex < 0 || marketIndex >= static_cast<int>(kMarketCount)) return;
    const std::size_t good = gTrade.selectedGood;
    const int amount = gTrade.cargo[good];
    if (amount == 0) {
        setMessage(std::string("没有") + std::string(kGoodNames[good]) + "；X换货，1买，2卖。");
        return;
    }
    auto& market = gTrade.markets[static_cast<std::size_t>(marketIndex)];
    int revenue = 0;
    for (int i = 0; i < amount; ++i) {
        revenue += sellPrice(market, good);
        market.stock[good] = std::min(32, market.stock[good] + 1);
    }
    const int realized = revenue - gTrade.cargoCost[good];
    gTrade.credits += revenue;
    gTrade.profit += realized;
    gTrade.cargo[good] = 0;
    gTrade.cargoCost[good] = 0;
    setMessage("售出" + std::to_string(amount) + "份" + std::string(kGoodNames[good]) +
               "，收入" + std::to_string(revenue) + "，实利" + (realized >= 0 ? "+" : "") +
               std::to_string(realized) + "。");
}

void cycleRefit(int dockedMarket) {
    if (dockedMarket < 0) {
        setMessage("先靠泊，才能选择或安装货舱改装。");
        return;
    }
    if (gTrade.bay == BayType::None) gTrade.selectedRefit = 1 - gTrade.selectedRefit;
    else if (!gTrade.engineRefit) gTrade.selectedRefit = 2;
    else setMessage("舱型与矢量喷口均已装好；继续完成贸易目标。");
}

void buyRefit(int marketIndex, FlightState& ship) {
    if (marketIndex < 0 || marketIndex >= static_cast<int>(kMarketCount)) {
        setMessage("需靠泊星港才能安装改装。");
        return;
    }
    int cost = 0;
    if (gTrade.bay == BayType::None) cost = gTrade.selectedRefit == 0 ? 150 : 135;
    else if (!gTrade.engineRefit) cost = 190;
    else {
        setMessage("所有改装已完成；继续逐利完成航约。");
        return;
    }
    constexpr int kWorkingCapitalReserve = 18;
    if (gTrade.credits < cost + kWorkingCapitalReserve) {
        setMessage("改装需" + std::to_string(cost) + "信用；请留18信用周转。");
        return;
    }
    gTrade.credits -= cost;
    if (gTrade.bay == BayType::None && gTrade.selectedRefit == 0) {
        gTrade.bay = BayType::General;
        ship.hullScale = 1.10f;
        gTrade.selectedRefit = 2;
        setMessage("综合扩舱完成：任意货物容量+3。");
    } else if (gTrade.bay == BayType::None) {
        gTrade.bay = BayType::Cold;
        ship.hullScale = 1.07f;
        gTrade.selectedRefit = 2;
        setMessage("冷藏隔舱完成：额外3粮格，粮食卖价+1/件。");
    } else {
        gTrade.engineRefit = true;
        ship.thrustMultiplier = 1.25f;
        setMessage("矢量喷口装好：推力提升25%，航线更快。");
    }
}

[[nodiscard]] std::string refitDescription() {
    if (gTrade.bay == BayType::None) {
        return gTrade.selectedRefit == 0 ? "综合扩舱+3 $150" : "冷藏隔舱+3粮 $135";
    }
    if (!gTrade.engineRefit) return "矢量喷口+25% $190";
    return "舱型与喷口已装好";
}

void buildRows(const WorldState& world, const DockInfo& dock) {
    for (std::size_t marketIndex = 0; marketIndex < kMarketCount; ++marketIndex) {
        const auto& market = gTrade.markets[marketIndex];
        const std::size_t good = gTrade.selectedGood;
        auto& value = gTrade.rowValues[marketIndex];
        value = "买" + std::to_string(buyPrice(market, good)) + "\t卖" +
                std::to_string(sellPrice(market, good)) + "\t存" + std::to_string(market.stock[good]);
        gTrade.rows[marketIndex] = {marketName(world, dock, static_cast<int>(marketIndex)), value};
    }
    gTrade.rowValues[4] = std::to_string(capacityUsed()) + "/" + std::to_string(cargoLimit()) +
                          "\t粮" + std::to_string(gTrade.cargo[Food]) +
                          "\t矿" + std::to_string(gTrade.cargo[Ore]) +
                          "\t电" + std::to_string(gTrade.cargo[Cells]);
    gTrade.rows[4] = {"货舱", gTrade.rowValues[4]};
    gTrade.rowValues[5] = "粮$" + std::to_string(gTrade.cargoCost[Food]) +
                          "\t矿$" + std::to_string(gTrade.cargoCost[Ore]) +
                          "\t电$" + std::to_string(gTrade.cargoCost[Cells]);
    gTrade.rows[5] = {"成本", gTrade.rowValues[5]};
    gTrade.rowValues[6] = "现金$" + std::to_string(gTrade.credits) +
                          "\t实利$" + std::to_string(gTrade.profit) + "/600";
    gTrade.rows[6] = {"财务", gTrade.rowValues[6]};
    gTrade.rowValues[7] = refitDescription();
    gTrade.rows[7] = {"改装", gTrade.rowValues[7]};
}

void updateStationActivity(WorldState& world, const DockInfo& dock) {
    for (int market = 0; market < static_cast<int>(kMarketCount); ++market) {
        const int entityIndex = dock.stationEntities[static_cast<std::size_t>(market)];
        if (entityIndex < 0 || static_cast<std::size_t>(entityIndex) >= world.entities.size()) continue;
        auto& entity = world.entities[static_cast<std::size_t>(entityIndex)];
        entity.activity = dock.dockedMarket == market ? 0.42f : dock.selectedMarket == market ? 0.28f : 0.12f;
    }
}

} // namespace

void resetTrade() {
    gTrade = TradeState{};
    initializeMarkets();
    gTradeInitialized = true;
}

void updateTrade(ModeContext& context) {
    if (!gTradeInitialized) resetTrade();
    const auto& input = context.input;
    auto& world = context.world;
    auto& hud = context.hud;

    if (input.wasPressed(Action::Restart)) resetTrade();
    configureStations(world);
    advanceMarkets(context.dt);
    if (gTrade.messageClock > 0.0f) gTrade.messageClock -= std::max(0.0f, context.dt);

    const DockInfo dock = inspectDock(world);
    auto& feedback = context.feedback;
    feedback = {.docked = dock.dockedMarket};
    if (input.wasPressed(Action::Scan)) {
        gTrade.selectedGood = (gTrade.selectedGood + 1) % GoodCount;
        feedback.action = Cue::Select;
    }
    if (input.wasPressed(Action::Confirm)) {
        cycleRefit(dock.dockedMarket);
        feedback.action = dock.dockedMarket >= 0 && !gTrade.engineRefit ? Cue::Select : Cue::Reject;
    }
    const int previousCredits = gTrade.credits;
    if (input.wasPressed(Action::Option1)) {
        if (dock.dockedMarket >= 0) buyAt(dock.dockedMarket);
        else setMessage("目标港未靠泊；飞近30单位内再交易。");
    }
    if (input.wasPressed(Action::Option2)) {
        if (dock.dockedMarket >= 0) sellAt(dock.dockedMarket);
        else setMessage("目标港未靠泊；飞近30单位内再交易。");
    }
    if (input.wasPressed(Action::Option3)) buyRefit(dock.dockedMarket, world.ship);
    if (input.wasPressed(Action::Option1) || input.wasPressed(Action::Option2) ||
        input.wasPressed(Action::Option3))
        feedback.action = previousCredits != gTrade.credits ? Cue::Accept : Cue::Reject;

    world.ship.hullScale = gTrade.bay == BayType::General ? 1.10f :
                           gTrade.bay == BayType::Cold ? 1.07f : 1.0f;
    world.ship.thrustMultiplier = gTrade.engineRefit ? 1.25f : 1.0f;
    world.convoys = {};
    updateStationActivity(world, dock);

    if (!gTrade.complete && gTrade.profit >= kProfitGoal && gTrade.bay != BayType::None) {
        gTrade.complete = true;
        setMessage("航约达成：贸易实利600，专用货舱已付费安装！");
    }

    const int focus = dock.dockedMarket >= 0 ? dock.dockedMarket :
                      dock.selectedMarket >= 0 ? dock.selectedMarket : dock.nearestMarket;
    const std::string_view focusName = marketName(world, dock, focus);
    const bool docked = dock.dockedMarket >= 0;
    gTrade.line1 = std::string(docked ? "已靠泊 " : "目标未靠泊 ") + std::string(focusName) +
                   " | 货类" + std::string(kGoodNames[gTrade.selectedGood]);
    if (gTrade.messageClock > 0.0f && !gTrade.message.empty()) gTrade.line2 = gTrade.message;
    else if (gTrade.complete) gTrade.line2 = "航约完成：现金与实利分列，仍可继续经营。";
    else if (gTrade.bay == BayType::Cold) gTrade.line2 = "四港列示买/卖/库存；冷藏粮卖价另加1。";
    else gTrade.line2 = "四港列示选中货类买/卖/库存；同港往返会亏。";
    buildRows(world, dock);

    static constexpr std::array<std::string_view, 2> hints{
        "1买至多3件 · 2卖当前货类全部",
        "X换货 · Enter选舱型 · 3付费安装",
    };
    hud.mode = Mode::Trade;
    hud.title = {};
    hud.line1 = gTrade.line1;
    hud.line2 = gTrade.line2;
    hud.rows = gTrade.rows;
    hud.hints = hints;
    const float profitProgress = std::clamp(static_cast<float>(std::max(0, gTrade.profit)) / kProfitGoal, 0.0f, 1.0f);
    hud.progress = gTrade.complete ? 1.0f : (gTrade.bay != BayType::None ? profitProgress : std::min(0.95f, profitProgress));
}

} // namespace yonder
