#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "Texture.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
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

TEST_F(PickupTests, OneFlashlightIsEnough)
{
    EXPECT_FALSE(kit.switchFlashlight());
    EXPECT_FALSE(kit.flashlightOn);
    place("item_flashlight");
    ASSERT_EQ(collect().size(), 1u);
    EXPECT_TRUE(kit.flashlightOn);
    place("item_flashlight");
    EXPECT_TRUE(collect().empty());
    EXPECT_FALSE(combat.props.back().consumed);
    EXPECT_TRUE(kit.switchFlashlight());
    EXPECT_FALSE(kit.flashlightOn);
    EXPECT_TRUE(kit.switchFlashlight());
    EXPECT_TRUE(kit.flashlightOn);
}

TEST_F(PickupTests, TheFlashlightUsesItsBatteryAndAnotherOneRenewsIt)
{
    map.setFlashlightBatterySeconds(60.0);
    place("item_flashlight");
    collect();
    EXPECT_FALSE(kit.drainFlashlight(30.0, 60.0));
    EXPECT_DOUBLE_EQ(kit.flashlightCharge, 0.5);
    EXPECT_DOUBLE_EQ(kit.flashlightStrength(), 1.0);
    kit.switchFlashlight();
    EXPECT_FALSE(kit.drainFlashlight(600.0, 60.0)); // Nothing is lost while it is off.
    EXPECT_DOUBLE_EQ(kit.flashlightCharge, 0.5);
    kit.switchFlashlight();
    EXPECT_FALSE(kit.drainFlashlight(24.0, 60.0));
    EXPECT_LT(kit.flashlightStrength(), 0.7);
    EXPECT_TRUE(kit.drainFlashlight(7.0, 60.0));
    EXPECT_FALSE(kit.flashlightOn);
    EXPECT_FALSE(kit.drainFlashlight(1.0, 60.0));
    EXPECT_FALSE(kit.switchFlashlight());
    EXPECT_FALSE(kit.flashlightOn);
    EXPECT_STREQ(kit.missingLight(), kFlashlightEmptyMessage);

    place("item_flashlight");
    ASSERT_EQ(collect().size(), 1u);
    EXPECT_TRUE(kit.flashlightOn);
    EXPECT_DOUBLE_EQ(kit.flashlightCharge, 1.0);
    place("item_flashlight");
    EXPECT_TRUE(collect().empty()); // A full battery needs no other.
    EXPECT_FALSE(kit.drainFlashlight(600.0, 0.0)); // A world without the setting.
}

TEST_F(PickupTests, AmmunitionStaysWhereItIsWithoutAWeapon)
{
    place("ammo_box");
    place("crate").pickupWeapon = "unknown.json";
    EXPECT_TRUE(collect().empty());
    EXPECT_FALSE(combat.props[0].consumed);
    EXPECT_FALSE(combat.props[1].consumed);
}

TEST_F(PickupTests, AnEnemyGivesUpItsWeaponWhenItIsDead)
{
    const auto directory = std::filesystem::path(::testing::TempDir()) / "nurcade-carried-weapon";
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "rifle.json") << R"({ "weapon": "rifle",
        "ammo": { "magazineSize": 2, "maxAmmo": 4 }, "animations": { "idle": { "files": ["a.png"] } } })";
    SceneLoader::Scene scene;
    scene.playerWeapons = { { "rifle.json", true, false } };
    arsenal.load(scene, { .directory = (directory / "").string(),
        .loadTexture = [](const std::string&, int, int) { return std::make_shared<Texture>(2, 2); },
        .reportError = [](const std::string& message) { FAIL() << message; } });
    std::filesystem::remove_all(directory);

    SceneLoader::SpriteInstance guard;
    guard.name = "guard";
    guard.spriteSet = "guard";
    guard.xCell = guard.yCell = 1.5;
    guard.maxHealth = guard.health = 30.0;
    guard.pickupWeapon = "rifle.json";
    SpriteLooks looks;
    looks["guard"];
    const auto spawn = [&] { return *combat.spawn(guard, looks, map, sprites, kCell, "world", "roof"); };
    auto body = spawn();
    EXPECT_TRUE(collect().empty());
    EXPECT_FALSE(combat.offersWeapon(combat.props.back()));

    combat.actors.back().dead = true;
    EXPECT_TRUE(combat.offersWeapon(combat.props.back()));
    const auto notices = collect();
    ASSERT_EQ(notices.size(), 1u);
    EXPECT_EQ(notices[0].message, "Weapon acquired: rifle");
    EXPECT_TRUE(arsenal.armed());
    EXPECT_TRUE(sprites.get(body)->visible); // The body stays, without the weapon.
    EXPECT_TRUE(sprites.get(body)->weaponTaken);
    EXPECT_TRUE(collect().empty());

    combat.clear();
    body = spawn();
    EXPECT_TRUE(sprites.get(body)->visible);
    EXPECT_TRUE(sprites.get(body)->weaponTaken);
}

} // namespace

TEST_F(PickupTests, ARecordingIsHeardOnceAndATerminalStaysWhereItIs)
{
    place("item_drive").recording = "plan";
    auto& terminal = place("item_terminal");
    terminal.recording = "copy";
    terminal.fixed = true;
    const auto notices = collect();
    ASSERT_EQ(notices.size(), 2u);
    EXPECT_EQ(notices[0].recording, "plan");
    EXPECT_EQ(notices[0].spriteIndex, combat.props[0].spriteIndex) << "The player hands it over.";
    EXPECT_EQ(notices[1].recording, "copy");
    EXPECT_EQ(notices[1].spriteIndex, kInvalidSpriteIndex);
    EXPECT_FALSE(sprites.get(combat.props[0].spriteIndex)->visible);
    EXPECT_TRUE(sprites.get(combat.props[1].spriteIndex)->visible);
    EXPECT_TRUE(collect().empty());
}
