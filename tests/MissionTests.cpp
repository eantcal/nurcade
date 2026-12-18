#include "Lifts.h"
#include "Mission.h"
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
    EXPECT_EQ(mission.objective(kit, lifts), "Find the blue key");
    kit.addKey("blue");
    EXPECT_EQ(mission.objective(kit, lifts), "Reach Vault");
    mission.load("world", nlohmann::json::object());
    EXPECT_FALSE(mission.goal().configured);
    EXPECT_EQ(mission.objective(kit, lifts), "");
}
