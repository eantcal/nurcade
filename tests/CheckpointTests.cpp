#include "Checkpoint.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;

struct CheckpointTests : ::testing::Test {
    CheckpointTests()
    {
        const std::vector<Cell> cells(3 * 5, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 3, 5));
        map.resizeCell(static_cast<std::uint32_t>(kCell), static_cast<std::uint32_t>(kCell));
        moveTo(1.5);
        place("station", 1.5).savePoint = true;
        place("medikit", 3.5);
    }

    RuntimeSpriteInfo& place(const std::string& name, double column)
    {
        Sprite sprite;
        sprite.x = column * kCell;
        sprite.y = 1.5 * kCell;
        RuntimeSpriteInfo info;
        info.spriteIndex = sprites.add(sprite);
        info.persistenceKey = name;
        combat.props.push_back(info);
        return combat.props.back();
    }

    void moveTo(double column) { player.setPos({ column * kCell, 1.5 * kCell }); }
    bool update(int kills = 0) { return points.update(player, map, sprites, combat, kit, arsenal, kills); }
    GameProgress progress() { return { player, map, sprites, combat, life, kit, arsenal }; }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    SpriteCollection sprites;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
    PlayerKit kit;
    Arsenal arsenal;
    SavePoints points;
};

} // namespace

TEST_F(CheckpointTests, BringsBackThePlayerAndTheItemsTakenLater)
{
    kit.addKey("red");
    life.stats.health = 70.0;
    const auto checkpoint = GameCheckpoint::take("hall", progress());
    EXPECT_TRUE(checkpoint.valid);
    EXPECT_EQ(checkpoint.layerId, "hall");

    moveTo(3.5);
    kit.addKey("blue");
    life.stats.health = 0.0;
    auto& medikit = combat.props[1];
    medikit.consumed = true;
    combat.markConsumed(medikit);
    sprites.get(medikit.spriteIndex)->visible = false;

    checkpoint.restore(progress());
    EXPECT_EQ(player.getX(), static_cast<int>(1.5 * kCell));
    EXPECT_EQ(kit.keys, std::vector<std::string>{ "red" });
    EXPECT_DOUBLE_EQ(life.stats.health, 70.0);
    EXPECT_FALSE(medikit.consumed);
    EXPECT_TRUE(sprites.get(medikit.spriteIndex)->visible);
}

TEST_F(CheckpointTests, NobodyRestartsBadlyHurtAfterAPassage)
{
    life.stats.maxHealth = 100.0;
    life.stats.health = 5.0;
    EXPECT_DOUBLE_EQ(GameCheckpoint::takeAfterPassage("school", progress()).combatStats.health, 60.0);
    EXPECT_DOUBLE_EQ(life.stats.health, 5.0); // Only the next attempt is easier.
    life.stats.health = 90.0;
    EXPECT_DOUBLE_EQ(GameCheckpoint::takeAfterPassage("school", progress()).combatStats.health, 90.0);
}

TEST_F(CheckpointTests, KeepsTheGuideSpriteHidden)
{
    const auto guide = combat.props[1].spriteIndex;
    GameCheckpoint::take("hall", progress()).restore(progress(), guide);
    EXPECT_FALSE(sprites.get(guide)->visible);
    EXPECT_TRUE(sprites.get(combat.props[0].spriteIndex)->visible);
}

TEST_F(CheckpointTests, AStationAsksOnlyWhenThereIsSomethingNewToSave)
{
    EXPECT_TRUE(update());
    EXPECT_TRUE(points.panel().visible);
    EXPECT_FALSE(update());
    points.confirm();
    EXPECT_FALSE(points.panel().visible);
    EXPECT_FALSE(update());

    moveTo(4.5);
    EXPECT_FALSE(update());
    moveTo(1.5);
    EXPECT_FALSE(update()) << "Nothing changed since the last time.";
    EXPECT_TRUE(update(1)) << "An enemy has been killed.";
}

TEST_F(CheckpointTests, ARefusedStationAsksAgainAfterThePlayerReturns)
{
    EXPECT_TRUE(update());
    points.cancel();
    EXPECT_FALSE(update());
    EXPECT_FALSE(points.panel().visible);
    moveTo(4.5);
    EXPECT_FALSE(update());
    moveTo(1.5);
    EXPECT_TRUE(update());
    moveTo(4.5);
    EXPECT_FALSE(update());
    EXPECT_FALSE(points.panel().visible) << "Walking away closes the panel.";
}
