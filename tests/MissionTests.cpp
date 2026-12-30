#include "Lifts.h"
#include "Mission.h"
#include "MissionPanel.h"
#include "Pickups.h"

#include <gtest/gtest.h>

namespace {

nlohmann::json missionWorld()
{
    return nlohmann::json::parse(R"({
        "gameGoal": { "layer": "vault", "requiredKey": "blue", "row": 2, "column": 3 },
        "layers": [
            { "id": "hall", "name": "Hall", "spriteInstances": [
                { "name": "guard", "maxHealth": 50, "chasePlayer": true },
                { "name": "blue_key", "spriteSet": "item_key_blue" },
                { "name": "barrel", "explosive": true },
                { "name": "hidden_key", "spriteSet": "item_key_red", "visible": false } ] },
            { "id": "vault", "name": "Vault", "spriteInstances": [
                { "name": "guard", "maxHealth": 50, "chasePlayer": true },
                { "name": "medikit" } ] }
        ] })");
}

struct MissionTests : ::testing::Test {
    MissionTests() { mission.load("world", missionWorld()); }

    Mission mission;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
};

} // namespace

TEST_F(MissionTests, CountsTheObjectivesOfAllLevels)
{
    const auto stats = mission.stats(combat);
    EXPECT_EQ(stats.totalEnemies, 2);
    EXPECT_EQ(stats.totalKeys, 1);
    EXPECT_EQ(stats.totalItems, 2);
    EXPECT_EQ(stats.totalDestructibleProps, 1);
    EXPECT_EQ(stats.killedEnemies + stats.collectedKeys + stats.acquiredItems + stats.destroyedProps, 0);
    EXPECT_EQ(mission.keyLayers().at("blue"), "hall");
}

TEST_F(MissionTests, TheCurrentLevelOverridesTheLedger)
{
    combat.ledger.actors["world|vault|guard"].dead = true;
    combat.ledger.consumed["world|hall|blue_key"] = true;
    combat.ledger.exploded["world|hall|barrel"] = true;
    SpriteActor guard;
    guard.persistenceKey = "world|hall|guard";
    guard.health = 50.0;
    combat.actors.push_back(guard);
    auto stats = mission.stats(combat);
    EXPECT_EQ(stats.killedEnemies, 1);
    EXPECT_EQ(stats.collectedKeys, 1);
    EXPECT_EQ(stats.acquiredItems, 1);
    EXPECT_EQ(stats.destroyedProps, 1);

    combat.actors.front().health = 0.0;
    EXPECT_EQ(mission.stats(combat).killedEnemies, 2);
}

TEST_F(MissionTests, AsksForTheKeyAndThenForTheGoal)
{
    Lifts lifts;
    lifts.load(missionWorld());
    PlayerKit kit;
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Find the blue key");
    kit.addKey("blue");
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Reach Vault");
    mission.load("world", nlohmann::json::object());
    EXPECT_FALSE(mission.goal().configured);
    EXPECT_EQ(mission.objective(kit, lifts, combat), "");
}

namespace {

// A building with a node on two floors, entered by a train.
struct NodeMissionTests : MissionTests {
    NodeMissionTests()
    {
        mission.load("world", nlohmann::json::parse(R"({
            "gameGoal": { "layer": "roof", "row": 2, "column": 3 },
            "mission": { "title": "BREACH", "briefing": [ "One", "", "Two" ], "nodeSpriteSet": "node",
                "exitName": "Lift-off", "exitObjective": "Board the ship",
                "nextWorld": "next.world.json", "restartOnDeath": true, "losesWeapons": true },
            "layers": [
                { "id": "train" },
                { "id": "roof", "spriteInstances": [
                    { "name": "a", "spriteSet": "node", "explosive": true },
                    { "name": "barrel", "explosive": true } ] },
                { "id": "lab", "spriteInstances": [ { "name": "b", "spriteSet": "node", "explosive": true } ] } ],
            "layerTransitions": [ { "fromLayer": "train", "toLayer": "roof", "automaticSeconds": 5 } ]
        })"));
    }

    void destroy(const std::string& node) { combat.ledger.exploded["world|" + node] = true; }

    PlayerKit kit;
    Lifts lifts;
};

} // namespace

TEST_F(NodeMissionTests, ReadsTheStory)
{
    const auto& plan = mission.plan();
    EXPECT_EQ(plan.title, "BREACH");
    EXPECT_EQ(plan.briefing.size(), 3u);
    EXPECT_EQ(plan.nextWorld, "next.world.json");
    EXPECT_TRUE(plan.restartOnDeath);
    EXPECT_TRUE(plan.losesWeapons);
    EXPECT_NE(spokenBriefing(plan).find("Two"), std::string::npos);
    mission.load("world", missionWorld());
    EXPECT_TRUE(mission.plan().title.empty());
    EXPECT_FALSE(mission.plan().restartOnDeath);
}

TEST_F(NodeMissionTests, TheGoalCanCoverAWholeCarriage)
{
    mission.load("world", nlohmann::json::parse(
        R"({ "gameGoal": { "layer": "roof", "row": 4, "rows": 8, "column": 10 }, "layers": [ { "id": "roof" } ] })"));
    for (int row = 4; row < 12; ++row) {
        EXPECT_EQ(mission.goalState("roof", row, 10, kit, combat), GoalState::Reached) << row;
    }
    EXPECT_EQ(mission.goalState("roof", 3, 10, kit, combat), GoalState::Away);
    EXPECT_EQ(mission.goalState("roof", 12, 10, kit, combat), GoalState::Away);
    EXPECT_EQ(mission.goalState("roof", 8, 9, kit, combat), GoalState::Away);
}

TEST_F(NodeMissionTests, CountsNodesApartAndLeavesTheTrainOutOfTheSectors)
{
    destroy("lab|b");
    combat.ledger.visitedLayers = { "train", "lab" };
    const auto stats = mission.stats(combat);
    EXPECT_EQ(stats.totalNodes, 2);
    EXPECT_EQ(stats.remainingNodes(), 1);
    EXPECT_EQ(stats.totalDestructibleProps, 1);
    EXPECT_EQ(stats.destroyedProps, 0);
    EXPECT_EQ(stats.totalSectors, 2);
    EXPECT_EQ(stats.exploredSectors, 1);
    EXPECT_EQ(lockedGoalMessage(mission.plan(), stats), "Lift-off locked: 1 alien node left");
}

TEST_F(NodeMissionTests, AnEnemyShutOutByItsNodeCountsAsStopped)
{
    mission.load("world", nlohmann::json::parse(R"({ "layers": [ { "id": "lab", "spriteInstances": [
        { "name": "b", "spriteSet": "node", "explosive": true },
        { "name": "late", "maxHealth": 10, "chasePlayer": true, "portal": "b" },
        { "name": "early", "maxHealth": 10, "chasePlayer": true, "portal": "b" },
        { "name": "guard", "maxHealth": 10, "chasePlayer": true } ] } ] })"));
    combat.ledger.actors["world|lab|late"].visible = false;
    combat.ledger.actors["world|lab|early"].visible = true;
    EXPECT_EQ(mission.stats(combat).totalEnemies, 3);
    EXPECT_EQ(mission.stats(combat).killedEnemies, 0);
    destroy("lab|b");
    EXPECT_EQ(mission.stats(combat).killedEnemies, 1);
}

TEST_F(NodeMissionTests, TheGoalOpensWhenAllNodesAreDestroyed)
{
    EXPECT_EQ(mission.goalState("roof", 2, 2, kit, combat), GoalState::Away);
    EXPECT_EQ(mission.goalState("lab", 2, 3, kit, combat), GoalState::Away);
    EXPECT_EQ(mission.goalState("roof", 2, 3, kit, combat), GoalState::Locked);
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Alien nodes left: 2");
    EXPECT_EQ(mission.nodeLayer("lab", combat), "lab");
    destroy("lab|b");
    EXPECT_EQ(mission.nodeLayer("lab", combat), "roof");
    destroy("roof|a");
    EXPECT_EQ(mission.nodeLayer("lab", combat), "");
    EXPECT_EQ(mission.goalState("roof", 2, 3, kit, combat), GoalState::Reached);
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Board the ship");
}

TEST_F(MissionTests, UnlimitedAttemptsNeverEndTheGame)
{
    life.unlimitedAttempts = true;
    for (int death = 0; death < 10; ++death) {
        life.takeDamage(1000.0);
        ASSERT_EQ(life.update(10.0), PlayerLife::Event::RespawnDue);
        life.restart();
    }
    EXPECT_FALSE(life.gameOver);
    EXPECT_TRUE(life.unlimitedAttempts);
}

TEST_F(MissionTests, CountsOnlyTheEnemiesOfTheDifficulty)
{
    auto world = missionWorld();
    world["layers"][0]["spriteInstances"].push_back(
        { { "name", "extra" }, { "maxHealth", 50 }, { "chasePlayer", true }, { "fromDifficulty", "veteran" } });
    mission.load("world", world);
    EXPECT_EQ(mission.stats(combat).totalEnemies, 2);
    mission.load("world", world, Difficulty::NoWayBack);
    EXPECT_EQ(mission.stats(combat).totalEnemies, 3);
}
