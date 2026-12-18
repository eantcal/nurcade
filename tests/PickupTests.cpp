#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;

class PickupTests : public ::testing::Test {
protected:
    PickupTests()
    {
        const std::vector<Cell> cells(3 * 5, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 3, 5));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
        player.setPos({ 1.5 * kCell, 1.5 * kCell });
    }

    RuntimeSpriteInfo& place(const std::string& spriteSet, double column = 1.5)
    {
        Sprite sprite;
        sprite.x = column * kCell;
        sprite.y = 1.5 * kCell;
        sprite.scale = kCell * 0.5;
        RuntimeSpriteInfo info;
        info.spriteIndex = sprites.add(sprite);
        info.spriteSet = spriteSet;
        info.persistenceKey = spriteSet + std::to_string(combat.props.size());
        combat.props.push_back(info);
        return combat.props.back();
    }

    std::vector<PickupNotice> collect()
    {
        return collectPickups(player, map, sprites, combat, life, kit, arsenal);
    }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    SpriteCollection sprites;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
    PlayerKit kit;
    Arsenal arsenal;
};

TEST_F(PickupTests, TakesAKeyOnceAndOnlyWhenItIsNear)
{
    place("item_key_blue").keyId = "blue";
    place("item_key_red", 3.5).keyId = "red";
    const auto notices = collect();
    ASSERT_EQ(notices.size(), 1u);
    EXPECT_EQ(notices[0].message, "Acquired blue key");
    EXPECT_EQ(kit.keys, std::vector<std::string>{ "blue" });
    EXPECT_TRUE(kit.opens("blue"));
    EXPECT_TRUE(kit.opens(""));
    EXPECT_FALSE(kit.opens("red"));
    EXPECT_FALSE(sprites.get(combat.props[0].spriteIndex)->visible);
    EXPECT_TRUE(combat.ledger.consumed.at("item_key_blue0"));
    EXPECT_TRUE(collect().empty());
}

TEST_F(PickupTests, HealthyPlayersLeaveTheMedikit)
{
    place("medikit");
    EXPECT_TRUE(collect().empty());
    life.stats.health = 50.0;
    const auto notices = collect();
    ASSERT_EQ(notices.size(), 1u);
    EXPECT_EQ(notices[0].message, "Health restored (+35)");
    EXPECT_DOUBLE_EQ(life.stats.health, 85.0);
}

TEST_F(PickupTests, HealingStopsAtFullHealth)
{
    place("medikit").pickupHealth = 80.0;
    life.stats.health = 50.0;
    collect();
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);
}

TEST_F(PickupTests, EveryComputerTellsMoreAboutTheFloor)
{
    place("computer");
    collect();
    EXPECT_TRUE(kit.mapUnlocked);
    EXPECT_FALSE(kit.mapShowsActors);
    place("computer");
    collect();
    EXPECT_TRUE(kit.mapShowsActors);
    EXPECT_FALSE(kit.mapShowsSupplies);
    place("computer");
    collect();
    EXPECT_TRUE(kit.mapShowsSupplies);
}

TEST_F(PickupTests, AmmunitionStaysWhereItIsWithoutAWeapon)
{
    place("ammo_box");
    place("crate").pickupWeapon = "unknown.json";
    EXPECT_TRUE(collect().empty());
    EXPECT_FALSE(combat.props[0].consumed);
    EXPECT_FALSE(combat.props[1].consumed);
}

} // namespace
