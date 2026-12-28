#include "Instruments.h"
#include "Lifts.h"
#include "Player.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;
constexpr double kStep = 0.1;

// Three levels. The lift in column 1 goes to the cellar and, with the blue key, to the vault.
class LiftTests : public ::testing::Test {
protected:
    LiftTests()
    {
        const std::vector<Cell> cells(3 * 5, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 3, 5));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
        lifts.load(nlohmann::json::parse(R"({
            "layers": [ { "id": "hall", "name": "Hall" }, { "id": "cellar" }, { "id": "vault", "name": "Vault" } ],
            "layerTransitions": [
                { "fromLayer": "hall", "toLayer": "cellar", "waitSeconds": 1,
                  "trigger": { "blockId": "0", "row": 1, "column": 1 },
                  "targetPlayerStart": { "xCell": 2.5, "yCell": 1.5, "facingDegrees": 90 } },
                { "fromLayer": "hall", "toLayer": "vault", "requiredKey": "blue",
                  "trigger": { "blockId": "0", "row": 1, "column": 1 } },
                { "fromLayer": "cellar", "toLayer": "hall",
                  "trigger": { "blockId": "0", "row": 1, "column": 2 } },
                { "fromLayer": "hall", "toLayer": "cellar" } ] })"));
        stand(1);
    }

    void stand(int column) { player.setPos({ (column + 0.5) * kCell, 1.5 * kCell }); }
    Lifts::Update update(bool boarding = false) { return lifts.update(layer, player, map, kStep, boarding); }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    PlayerKit kit;
    Lifts lifts;
    std::string layer = "hall";
};

TEST_F(LiftTests, TheRideTakesTheChosenTimeAndShakesTheView)
{
    ASSERT_EQ(lifts.transitions().size(), 3u); // The last entry has no trigger.
    EXPECT_TRUE(lifts.startsAt("hall", map, 1, 1));
    EXPECT_FALSE(lifts.startsAt("hall", map, 1, 2));

    EXPECT_TRUE(update().panelOpened);
    EXPECT_FALSE(update().panelOpened);
    EXPECT_EQ(lifts.panel().selectedIndex, 0u);
    const auto slope = player.getSlope();
    EXPECT_EQ(lifts.selectFloor(1, layer, kit), "");
    ASSERT_TRUE(lifts.ride());
    EXPECT_FALSE(lifts.panel().visible);

    int steps = 0;
    bool shaken = false;
    Lifts::Update result;
    while (!result.arrival && steps < 100) {
        result = update();
        shaken = shaken || player.getSlope() != slope;
        ++steps;
    }
    EXPECT_NEAR(steps * kStep, 1.0, kStep * 1.5);
    EXPECT_TRUE(shaken);
    ASSERT_TRUE(result.arrival);
    EXPECT_EQ(result.arrival->toLayer, "cellar");
    EXPECT_DOUBLE_EQ(result.arrival->targetPlayerStart.xCell, 2.5);

    layer = "cellar";
    stand(2);
    lifts.arrive(*result.arrival, map);
    for (int step = 0; step < 20; ++step) {
        EXPECT_FALSE(update().panelOpened); // Not again before the player steps out.
    }
    EXPECT_FALSE(lifts.shaking());
    stand(3);
    update();
    stand(2);
    EXPECT_TRUE(update().panelOpened);
}

TEST_F(LiftTests, LockedFloorsNeedTheirKey)
{
    update();
    EXPECT_EQ(lifts.selectFloor(2, layer, kit), "Access denied: blue key required");
    EXPECT_TRUE(lifts.panel().visible);
    kit.addKey("blue");
    EXPECT_EQ(lifts.selectFloor(2, layer, kit), "");
    EXPECT_TRUE(lifts.ride());
}

TEST_F(LiftTests, FloorsWithoutARouteAreRefused)
{
    layer = "cellar";
    stand(2);
    update();
    EXPECT_EQ(lifts.selectFloor(2, layer, kit), "No direct route to Vault");
    EXPECT_EQ(lifts.displayName("cellar"), "cellar");
}

TEST_F(LiftTests, TheSelectionWrapsAroundAndTheCurrentFloorClosesThePanel)
{
    update();
    lifts.moveSelection(-1);
    EXPECT_EQ(lifts.panel().selectedIndex, 2u);
    lifts.moveSelection(1);
    EXPECT_EQ(lifts.panel().selectedIndex, 0u);
    EXPECT_EQ(lifts.selectFloor(0, layer, kit), "");
    EXPECT_FALSE(lifts.panel().visible);
    EXPECT_FALSE(lifts.ride());
    EXPECT_FALSE(update().panelOpened);
}

TEST_F(LiftTests, PassengersDelayTheRideForOneSecondAtMost)
{
    update();
    lifts.selectFloor(1, layer, kit);
    int steps = 0;
    while (!update(true).arrival && steps < 100) {
        ++steps;
    }
    EXPECT_NEAR(steps * kStep, 2.0, kStep * 2.5);
}

TEST_F(LiftTests, ATrainArrivesByItselfAndKeepsThePlayerInPlace)
{
    lifts.load(nlohmann::json::parse(R"({
        "layers": [ { "id": "tunnel" }, { "id": "station" } ],
        "layerTransitions": [ { "fromLayer": "tunnel", "toLayer": "station", "automaticSeconds": 3 } ] })"));
    EXPECT_EQ(lifts.layerOrder(), std::vector<std::string>{ "station" }); // Nobody selects the tunnel.
    layer = "tunnel";
    stand(3);
    Lifts::Update result;
    int steps = 0;
    InstrumentReadings readings;
    double fastest = 0.0, distance = 0.0, summed = 0.0;
    while (!result.arrival && steps < 100) {
        result = update();
        ++steps;
        if (result.arrival) {
            break;
        }
        lifts.measure(layer, readings);
        EXPECT_GE(readings[InstrumentReadings::Distance], distance);
        distance = readings[InstrumentReadings::Distance];
        summed += readings[InstrumentReadings::Speed] / 3.6 * kStep;
        fastest = std::max(fastest, readings[InstrumentReadings::Speed]);
    }
    EXPECT_NEAR(fastest, 320.0, 1.0);
    EXPECT_NEAR(distance, summed, 0.05 * summed); // The distance agrees with the speed.
    lifts.measure("station", readings);
    EXPECT_DOUBLE_EQ(readings[InstrumentReadings::Speed], 0.0);
    EXPECT_DOUBLE_EQ(readings[InstrumentReadings::Progress], 1.0);
    EXPECT_NEAR(steps * kStep, 3.0, kStep * 1.5);
    ASSERT_TRUE(result.arrival);
    EXPECT_EQ(result.arrival->toLayer, "station");
    EXPECT_NEAR(result.arrival->targetPlayerStart.xCell, 3.5, 0.01);
    EXPECT_NEAR(result.arrival->targetPlayerStart.yCell, 1.5, 0.01);
}

} // namespace
