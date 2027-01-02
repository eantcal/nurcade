#include "BodyFall.h"
#include "Combat.h"
#include "Footing.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "SpriteModel.h"
#include "ViewWeapon.h"
#include "WorldJsonLoader.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <ranges>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;
constexpr double kStep = 1.0 / 30.0;

// An empty room with the player in the west.
class CombatTests : public ::testing::Test {
protected:
    CombatTests()
    {
        const std::vector<Cell> cells(3 * 12, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 3, 12));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
        player.setPos({ 1.5 * kCell, 1.5 * kCell });

        SpriteLook look;
        for (const auto* name : { "idle", "walk", "attack", "death", "explode" }) {
            SpriteAnimationClip clip;
            clip.name = name;
            clip.frameDurationMs = 100.0;
            clip.frameSets.resize(2);
            look.animations.push_back(clip);
        }
        looks = { { "enemy", look }, { "barrel", look }, { "blast", look }, { "debris", look } };
    }

    static SceneLoader::SpriteInstance enemy(const std::string& name, double column)
    {
        SceneLoader::SpriteInstance instance;
        instance.name = name;
        instance.spriteSet = "enemy";
        instance.xCell = column;
        instance.yCell = 1.5;
        instance.facingDegrees = 180.0;
        instance.chasePlayer = true;
        instance.detectionRadiusCells = 10.0;
        instance.maxHealth = instance.health = 30.0;
        instance.attackDamage = 20.0;
        return instance;
    }

    static SceneLoader::SpriteInstance gunner(const std::string& name, double column)
    {
        auto instance = enemy(name, column);
        instance.rangedAttack = true;
        instance.attackRangeCells = 10.0;
        return instance;
    }

    static SceneLoader::SpriteInstance barrel(const std::string& name, double column)
    {
        SceneLoader::SpriteInstance instance;
        instance.name = name;
        instance.spriteSet = "barrel";
        instance.xCell = column;
        instance.yCell = 1.5;
        instance.explosive = true;
        instance.explosiveHitPoints = 1.0;
        instance.explosionDamage = 50.0;
        instance.explosionRadiusCells = 2.0;
        instance.explosionSpriteSet = "blast";
        instance.destroyedSpriteSet = "debris";
        return instance;
    }

    std::size_t spawn(const SceneLoader::SpriteInstance& instance)
    {
        const auto index = combat.spawn(instance, looks, map, sprites, kCell, "world", "level").value();
        if (!combat.actors.empty() && combat.actors.back().spriteIndex == index) {
            // These tests are about the fight. The enemies already know where the player is.
            actorTactics::alert(combat.actors.back(), { player.getX(), player.getY() });
        }
        return index;
    }

    void update() { combat.update({ player, map, sprites }, kStep); }

    std::vector<std::string> played;
    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    SpriteCollection sprites;
    SpriteLooks looks;
    PlayerLife life;
    ActorSounds sounds{ [this](const std::string& file, int, std::stop_token) { played.push_back(file); } };
    Combat combat{ life, sounds };
};

TEST_F(CombatTests, RangedDamageFallsWithTheSquareOfTheDistance)
{
    spawn(gunner("gunner", 3.5));
    update();
    EXPECT_NEAR(life.stats.health, 100.0 - 20.0 / 4.0, 1e-9);
    EXPECT_GT(life.damageFlashOpacity(), 0.0);
    EXPECT_EQ(played, std::vector<std::string>{ Combat::rangedAttackSound });
}

TEST_F(CombatTests, ThePlayerStepsOverAnAmmunitionBoxButNotABarrel)
{
    auto box = barrel("ammo_box", 2.5);
    const auto boxSprite = spawn(box);
    spawn(barrel("barrel", 4.5));
    const auto at = [](double column) { return SpriteCollection::Point{ column * kCell, 1.5 * kCell }; };
    EXPECT_FALSE(sprites.bodyBlocksPlayer(at(2.0), at(3.0), kCell / 8));
    EXPECT_TRUE(sprites.bodyBlocksPlayer(at(4.0), at(5.0), kCell / 8));
    EXPECT_TRUE(sprites.bodyBlocksPath(at(2.0), at(3.0), kCell / 8)) << "Enemies still walk around it.";

    const auto look = [this](double column) {
        player.setPos({ column * kCell, 1.5 * kCell });
        for (int i = 0; i < 60; ++i) easeViewHeight(player, map, sprites, combat);
        return player.getCenterProj();
    };
    EXPECT_NEAR(0.64, look(2.5), 1e-6);
    EXPECT_NEAR(0.5, look(3.5), 1e-6);
    sprites.get(boxSprite)->visible = false;
    EXPECT_NEAR(0.5, look(2.5), 1e-6);
}

TEST_F(CombatTests, MeleeNeedsToBeCloseAndWaitsForItsCooldown)
{
    auto far = enemy("far", 3.5);
    far.speedCellsPerSecond = 0.0;
    spawn(far);
    update();
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);

    spawn(enemy("near", 1.8));
    update();
    EXPECT_DOUBLE_EQ(life.stats.health, 80.0);
    update();
    EXPECT_DOUBLE_EQ(life.stats.health, 80.0);
}

void giveTimedBite(Sprite& sprite)
{
    auto model = std::make_shared<SpriteModel>();
    auto& clip = model->rig.emplace().clips["attack"];
    clip.loop = false;
    clip.seconds = 0.6;
    clip.meleeImpactSeconds = 0.15;
    sprite.model = model;
}

TEST_F(CombatTests, TimedBiteCommitsToItsPoseAndHitsOnceEvenOnALongFrame)
{
    auto& sprite = *sprites.get(spawn(enemy("near", 1.8)));
    giveTimedBite(sprite);
    update();
    EXPECT_EQ(sprite.activeAnimation, "attack");
    EXPECT_EQ(life.stats.health, 100.0);
    const auto x = sprite.x;
    update();
    EXPECT_EQ(sprite.x, x);
    EXPECT_EQ(life.stats.health, 100.0);
    combat.update({ player, map, sprites }, 0.65);
    EXPECT_EQ(life.stats.health, 80.0);
    update();
    EXPECT_EQ(life.stats.health, 80.0);
}

TEST_F(CombatTests, DodgingDuringTheWindupSpendsTheBite)
{
    auto& sprite = *sprites.get(spawn(enemy("near", 1.8)));
    giveTimedBite(sprite);
    update();
    player.setPos({ 0.7 * kCell, 1.5 * kCell });
    combat.update({ player, map, sprites }, 0.2);
    player.setPos({ 1.5 * kCell, 1.5 * kCell });
    update();
    EXPECT_EQ(sprite.activeAnimation, "attack");
    EXPECT_EQ(life.stats.health, 100.0);
    EXPECT_TRUE(played.empty());
}

TEST_F(CombatTests, DeathCancelsAPendingBite)
{
    auto& sprite = *sprites.get(spawn(enemy("near", 1.8)));
    giveTimedBite(sprite);
    update();
    combat.actors.front().dead = true;
    combat.update({ player, map, sprites }, 0.25);
    EXPECT_EQ(sprite.activeAnimation, "death");
    EXPECT_EQ(life.stats.health, 100.0);
}

TEST_F(CombatTests, APunchHurtsOnlyWhatIsCloseAndMakesNoNoise)
{
    ViewWeapon fist;
    fist.setDamage(15.0);
    fist.setRangeCells(1.25);
    fist.setSilent(true);
    player.faceDegrees(0);

    auto far = enemy("far", 4.5);
    far.detectionRadiusCells = 1.0;
    spawn(far);
    combat.alertActors({ player, map, sprites }, fist);
    EXPECT_DOUBLE_EQ(combat.actors.front().noiseAlertSecondsRemaining, 0.0);
    EXPECT_FALSE(combat.firePlayerWeapon({ player, map, sprites }, fist));
    EXPECT_DOUBLE_EQ(combat.actors.front().health, 30.0);

    spawn(enemy("near", 2.5));
    EXPECT_TRUE(combat.firePlayerWeapon({ player, map, sprites }, fist));
    EXPECT_DOUBLE_EQ(combat.actors.back().health, 15.0);
    EXPECT_TRUE(combat.firePlayerWeapon({ player, map, sprites }, fist));
    EXPECT_TRUE(combat.actors.back().dead);

    fist.setSilent(false);
    combat.alertActors({ player, map, sprites }, fist);
    EXPECT_GT(combat.actors.front().noiseAlertSecondsRemaining, 0.0);
}

TEST_F(CombatTests, TheBeamOfTheFlashlightDrawsEnemies)
{
    player.faceDegrees(0);
    auto sleeper = enemy("sleeper", 7.5);
    sleeper.detectionRadiusCells = 1.0; // Too far away to see the player.
    sleeper.speedCellsPerSecond = 1.0;
    combat.spawn(sleeper, looks, map, sprites, kCell, "world", "level");
    auto& actor = combat.actors.front();
    const auto wait = [&](double seconds, bool light) {
        for (double time = 0.0; time < seconds; time += kStep) {
            combat.update({ player, map, sprites }, kStep, light);
        }
    };
    const auto start = sprites.get(actor.spriteIndex)->x;
    wait(1.5, false);
    EXPECT_FALSE(actor.mind.engaged);
    player.faceDegrees(90); // The light is on, but it points elsewhere.
    wait(1.5, true);
    EXPECT_FALSE(actor.mind.engaged);
    player.faceDegrees(0);
    wait(0.2, true); // A glimpse is not enough.
    EXPECT_FALSE(actor.mind.engaged);
    wait(2.0, true);
    EXPECT_TRUE(actor.mind.engaged);
    EXPECT_LT(sprites.get(actor.spriteIndex)->x, start - kCell * 0.5);
}

TEST_F(CombatTests, AWallHidesAnEnemyFromTheFlashlight)
{
    player.faceDegrees(0);
    auto sleeper = enemy("sleeper", 7.5);
    sleeper.detectionRadiusCells = 1.0;
    combat.spawn(sleeper, looks, map, sprites, kCell, "world", "level");
    std::vector<Cell> cells(3 * 12, 0);
    cells[1 * 12 + 4] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
    for (int i = 0; i < 300; ++i) {
        combat.update({ player, map, sprites }, kStep, true);
    }
    EXPECT_FALSE(combat.actors.front().mind.engaged);
}

TEST_F(CombatTests, PlasmaTakesTimeToArriveAndCanBeDodged)
{
    auto alien = gunner("alien", 6.5);
    alien.projectileSpeedCells = 6.0;
    spawn(alien);
    update();
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    EXPECT_EQ(played, std::vector<std::string>{ Combat::plasmaFireSound });
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);

    combat.actors.front().dead = true;
    for (int step = 0; step < 40; ++step) update();
    EXPECT_DOUBLE_EQ(life.stats.health, 80.0) << "The distance does not weaken it.";
    EXPECT_TRUE(combat.plasma.bolts.empty());

    combat.actors.front().dead = false;
    combat.actors.front().attackCooldownRemaining = 0.0;
    combat.actors.front().attackBurstShotsRemaining = 0;
    update();
    combat.actors.front().dead = true;
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    player.setPos({ 1.5 * kCell, 2.5 * kCell });
    for (int step = 0; step < 60; ++step) update();
    EXPECT_DOUBLE_EQ(life.stats.health, 80.0);
}

TEST_F(CombatTests, AMissileFollowsThePlayerAndItsBlastReachesAround)
{
    auto alien = gunner("alien", 9.5);
    alien.missileDamage = 30.0;
    alien.missileBlastCells = 1.0;
    alien.missileIntervalSeconds = 60.0;
    spawn(alien);
    auto& shooter = combat.actors.front();
    shooter.speedCellsPerSecond = 0.0;
    shooter.missileSecondsRemaining = 0.0;
    update();
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    ASSERT_TRUE(combat.plasma.bolts.front().missile());
    const auto speed = std::hypot(combat.plasma.bolts.front().velocity[0], combat.plasma.bolts.front().velocity[2]);
    shooter.attackDamage = 0.0; // Only the missile counts now.

    // It turns after a player who moves early, and hits.
    player.setPos({ 1.5 * kCell, 2.2 * kCell });
    for (int step = 0; step < 10; ++step) update();
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    EXPECT_GT(combat.plasma.bolts.front().velocity[2], 0.0);
    EXPECT_NEAR(std::hypot(combat.plasma.bolts.front().velocity[0], combat.plasma.bolts.front().velocity[2]), speed, speed * 0.02);
    EXPECT_FALSE(combat.plasma.smoke.empty());
    for (int step = 0; step < 60; ++step) update();
    EXPECT_TRUE(combat.plasma.bolts.empty());
    EXPECT_LT(life.stats.health, 100.0);
    EXPECT_GE(life.stats.health, 70.0);
    for (int step = 0; step < 200; ++step) update();
    EXPECT_TRUE(combat.plasma.smoke.empty());
    EXPECT_TRUE(combat.plasma.bursts.empty());
}

TEST_F(CombatTests, NobodyLaunchesAMissileAtArmsLength)
{
    auto alien = gunner("alien", 3.0);
    alien.missileDamage = 30.0;
    alien.missileBlastCells = 1.5;
    spawn(alien);
    combat.actors.front().missileSecondsRemaining = 0.0;
    update();
    EXPECT_TRUE(combat.plasma.bolts.empty());
    EXPECT_LT(life.stats.health, 100.0) << "It shoots in the usual way instead.";
}

TEST_F(CombatTests, AnEnemyThatBitesCanShootFromItsShouldersOnTheWay)
{
    auto alien = enemy("alien", 5.5);
    alien.launcher = { .damage = 14.0, .speedCells = 6.0, .rangeCells = 6.0, .intervalSeconds = 60.0, .color = { 1.0, 0.1, 0.05 },
        .muzzles = { { 0.1, 0.5, 0.2 }, { -0.1, 0.5, 0.2 } } };
    spawn(alien);
    auto& shooter = combat.actors.front();
    shooter.speedCellsPerSecond = 0.0;
    shooter.mind.engaged = true;
    shooter.launcherSecondsRemaining = 0.0;
    update();
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    const auto first = combat.plasma.bolts.front();
    EXPECT_DOUBLE_EQ(first.color[0], 1.0);
    EXPECT_FALSE(first.missile());
    int most = 0;
    for (int step = 0; step < 60; ++step) {
        update();
        most = (std::max)(most, static_cast<int>(combat.plasma.bolts.size()));
    }
    EXPECT_EQ(most, 2) << "The other muzzle follows.";
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0 - 2 * 14.0);

    // At arm's length it bites instead.
    player.setPos({ 5.1 * kCell, 1.5 * kCell });
    shooter.launcherSecondsRemaining = 0.0;
    update();
    EXPECT_TRUE(combat.plasma.bolts.empty());
}

TEST_F(CombatTests, FoulWaterWearsThePlayerDownSlowly)
{
    nu::rcade::BlockDefinition canal;
    canal.floor.present = true;
    canal.floor.liquid = nu::rcade::Liquid{ 0.3f, 0.0f, 1.5 };
    map.setBlockDefinition(1, canal);
    map.setBlockId(1, 1, 1);
    for (int step = 0; step < 15; ++step) update();
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);
    for (int step = 0; step < 50; ++step) update();
    EXPECT_DOUBLE_EQ(life.stats.health, 97.0);
    EXPECT_EQ(std::count(played.begin(), played.end(), std::string(Combat::wadingSound)), 3);

    player.setPos({ 3.5 * kCell, 1.5 * kCell });
    for (int step = 0; step < 90; ++step) update();
    EXPECT_DOUBLE_EQ(life.stats.health, 97.0);
}

TEST_F(CombatTests, ThePlayersPlasmaBurnsTheFirstBodyOnItsWay)
{
    auto first = enemy("first", 4.5);
    first.maxHealth = first.health = 100.0;
    spawn(first);
    spawn(enemy("second", 6.5));
    for (auto& actor : combat.actors) actor.speedCellsPerSecond = 0.0;
    player.faceDegrees(0);
    ViewWeapon weapon;
    weapon.setDamage(90.0);
    weapon.setRangeCells(20.0);
    weapon.setProjectileSpeed(14.0);
    EXPECT_FALSE(combat.firePlayerWeapon({ player, map, sprites }, weapon));
    ASSERT_EQ(combat.plasma.bolts.size(), 1U);
    EXPECT_DOUBLE_EQ(combat.actors[0].health, 100.0);
    for (int step = 0; step < 15; ++step) update();
    EXPECT_DOUBLE_EQ(combat.actors[0].health, 10.0);
    EXPECT_DOUBLE_EQ(combat.actors[1].health, 30.0);
    EXPECT_TRUE(combat.plasma.bolts.empty());
    EXPECT_TRUE(combat.plasma.marks.empty());
}

TEST_F(CombatTests, PlasmaLeavesABurnOnTheWallItHits)
{
    std::vector<Cell> cells(3 * 12, 0);
    for (const int row : { 0, 1, 2 }) cells[row * 12 + 7] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
    player.faceDegrees(0);
    ViewWeapon weapon;
    weapon.setDamage(90.0);
    weapon.setRangeCells(20.0);
    weapon.setProjectileSpeed(14.0);
    combat.firePlayerWeapon({ player, map, sprites }, weapon);
    for (int step = 0; step < 30; ++step) update();
    ASSERT_EQ(combat.plasma.marks.size(), 1U);
    const auto& mark = combat.plasma.marks.front();
    EXPECT_NEAR(mark.at[0], 7.0 * kCell, 1.0);
    EXPECT_NEAR(mark.at[1], 0.5 * kCell, 0.1 * kCell);
    EXPECT_DOUBLE_EQ(mark.normal[0], -1.0);
    EXPECT_NEAR(mark.reach[0], mark.radius, 1e-9);
    EXPECT_EQ(played.back(), Combat::plasmaImpactSound);

    for (std::size_t i = 0; i < 2 * Plasma::kMaxMarks; ++i) combat.plasma.burn(mark);
    EXPECT_EQ(combat.plasma.marks.size(), Plasma::kMaxMarks);
    combat.clear();
    EXPECT_TRUE(combat.plasma.marks.empty());
}

// A window four cells ahead of the player.
class WindowTests : public CombatTests {
protected:
    void build(int sill)
    {
        nu::rcade::BlockDefinition window;
        const nu::rcade::WallFootprint wall{ 0.45f, 0.0f, 0.55f, 1.0f };
        window.walls = { { 1, 0, sill, nu::rcade::WallSpanKind::Solid, true }, { 1, kLintel, kCellInt, nu::rcade::WallSpanKind::Solid, true },
            { 2, sill, kLintel, nu::rcade::WallSpanKind::Transparent, true } };
        for (auto& span : window.walls) span.footprint = wall;
        window.walls.back().footprint = nu::rcade::WallFootprint{ 0.497f, 0.0f, 0.503f, 1.0f };
        window.walls.back().glass = true;
        std::vector<Cell> cells(3 * 12, 0);
        for (const int row : { 0, 1, 2 }) cells[row * 12 + 11] = 1;
        ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
        map.setBlockDefinition(7, window);
        map.setBlockId(1, 5, 7);
        combat.enterLevel(map, "level");
        player.faceDegrees(0);
        rifle.setDamage(10.0);
        rifle.setRangeCells(9.0);
    }

    static constexpr int kCellInt = static_cast<int>(kCell);
    static constexpr int kLintel = static_cast<int>(0.78 * kCell);
    static constexpr WorldMap::Point2d kIn{ 1.5 * kCell, 1.5 * kCell };
    static constexpr WorldMap::Point2d kOut{ 8.5 * kCell, 1.5 * kCell };
    ViewWeapon rifle;
};

TEST_F(WindowTests, AShotBreaksTheGlassAndTheNextOnesGoThrough)
{
    build(static_cast<int>(0.28 * kCell));
    auto target = enemy("target", 8.5);
    target.speedCellsPerSecond = 0.0;
    spawn(target);
    const auto intact = map;
    EXPECT_TRUE(map.blocksAttack(kIn, kOut));
    EXPECT_FALSE(combat.firePlayerWeapon({ player, map, sprites }, rifle));
    EXPECT_TRUE(map.isGlassBroken(1, 5));
    EXPECT_EQ(played.back(), Combat::glassBreakSound);
    EXPECT_FALSE(combat.plasma.shards.empty());
    EXPECT_FALSE(map.blocksAttack(kIn, kOut));
    EXPECT_FALSE(map.blocksLineOfSight(kIn, kOut));
    EXPECT_TRUE(map.blocksMovement(kIn, kOut, 0.1 * kCell)) << "The sill still stops whoever walks.";
    ASSERT_EQ(combat.plasma.marks.size(), 1U) << "The bullet went on to the wall behind.";
    EXPECT_EQ(combat.plasma.marks.front().stain, Plasma::Stain::Bullet);
    EXPECT_TRUE(combat.firePlayerWeapon({ player, map, sprites }, rifle));

    for (int i = 0; i < 40; ++i) combat.plasma.advance(map, 0.05);
    EXPECT_TRUE(std::ranges::all_of(combat.plasma.shards, &Plasma::Shard::lying));
    for (int i = 0; i < 200; ++i) combat.plasma.advance(map, 0.05);
    EXPECT_TRUE(combat.plasma.shards.empty());

    // The window is still broken for whoever comes back.
    combat.clear();
    map = intact;
    combat.enterLevel(map, "another");
    EXPECT_FALSE(map.isGlassBroken(1, 5));
    combat.enterLevel(map, "level");
    EXPECT_TRUE(map.isGlassBroken(1, 5));
}

TEST_F(WindowTests, GlassWithoutASillOnlyCracks)
{
    build(3);
    combat.firePlayerWeapon({ player, map, sprites }, rifle);
    EXPECT_FALSE(map.isGlassBroken(1, 5));
    EXPECT_TRUE(map.blocksAttack(kIn, kOut));
    EXPECT_EQ(played, std::vector<std::string>{ Combat::glassCrackSound });
    ASSERT_EQ(combat.plasma.marks.size(), 1U);
    EXPECT_EQ(combat.plasma.marks.front().stain, Plasma::Stain::Crack);
}

TEST_F(CombatTests, BulletsAndExplosionsMarkTheWalls)
{
    std::vector<Cell> cells(3 * 12, 0);
    for (const int row : { 0, 1, 2 }) cells[row * 12 + 7] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
    player.faceDegrees(0);
    ViewWeapon shotgun;
    shotgun.setDamage(45.0);
    shotgun.setRangeCells(3.0);
    shotgun.setPellets(9);
    combat.firePlayerWeapon({ player, map, sprites }, shotgun);
    EXPECT_EQ(combat.plasma.marks.size(), 9U) << "Farther than the weapon hurts.";
    for (const auto& mark : combat.plasma.marks) EXPECT_EQ(mark.stain, Plasma::Stain::Bullet);

    combat.plasma.clear();
    ViewWeapon knife;
    knife.setDamage(30.0);
    knife.setRangeCells(1.25);
    player.setPos({ 6.2 * kCell, 1.5 * kCell });
    combat.firePlayerWeapon({ player, map, sprites }, knife);
    EXPECT_TRUE(combat.plasma.marks.empty());

    spawn(barrel("barrel", 6.5));
    combat.damageProp({ player, map, sprites }, combat.props.back(), 100.0);
    const auto soot = std::ranges::count(combat.plasma.marks, Plasma::Stain::Soot, &Plasma::Mark::stain);
    EXPECT_GE(soot, 2) << "On the floor and on the wall.";
    ASSERT_EQ(combat.plasma.bursts.size(), 1U) << "OpenGL shows real fire.";
    EXPECT_GT(combat.plasma.bursts.front().blast, kCell);
    const auto& wreck = combat.props.back();
    ASSERT_NE(sprites.get(wreck.explosionSpriteIndex), nullptr);
    EXPECT_TRUE(sprites.get(wreck.explosionSpriteIndex)->blast) << "It replaces the picture of the explosion.";
    combat.plasma.advance(map, Plasma::kBlastSeconds);
    EXPECT_EQ(combat.plasma.bursts.size(), 1U) << "The smoke stays longer than the fire.";
    combat.plasma.advance(map, Plasma::kBlastSmokeSeconds);
    EXPECT_TRUE(combat.plasma.bursts.empty());
}

TEST_F(CombatTests, MarksTurnWithTheLeafOfADoor)
{
    nu::rcade::BlockDefinition doorway;
    doorway.walls = { { 1, 0, static_cast<int>(kCell), nu::rcade::WallSpanKind::Transparent, true } };
    doorway.walls.front().footprint = nu::rcade::WallFootprint{ 0.48f, 0.0f, 0.52f, 1.0f };
    doorway.door.enabled = true;
    doorway.door.openTimeSeconds = 1.0;
    doorway.door.triggerDistanceCells = 1.35;
    std::vector<Cell> cells(3 * 12, 0);
    for (const int row : { 0, 1, 2 }) cells[row * 12 + 11] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
    map.setBlockDefinition(7, doorway);
    map.setBlockId(1, 5, 7);
    // As wide as the cell and as tall as the room, just behind the face of the panel, with the hinge in the north.
    auto mesh = std::make_shared<WorldModelMesh>();
    for (const auto& [x, y] : { std::pair{ 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } }) {
        mesh->vertices.push_back({});
        mesh->vertices.back().position = { x, y, 0.01f };
    }
    mesh->indices = { 0, 1, 2, 0, 2, 3 };
    WorldModel leaf{ mesh, 5.5 * kCell, 1.0 * kCell, 90.0, kCell };
    leaf.swingDegrees = 90.0;
    map.setModels({ leaf });

    Plasma plasma;
    const Plasma::Point from{ 5.2 * kCell, 0.5 * kCell, 1.7 * kCell }, to{ 5.8 * kCell, 0.5 * kCell, 1.7 * kCell };
    const auto closed = plasma.trace(map, from, to);
    ASSERT_TRUE(closed && closed->mark && closed->mark->leaf);
    EXPECT_NEAR(closed->mark->at[0], 5.49 * kCell, 1e-3);
    plasma.burn(*closed->mark);

    // Pushed from the west, the leaf ends along the north side of the room beyond.
    map.updateDoors(4.5 * kCell, 1.5 * kCell, {}, 0.5);
    plasma.advance(map, 0.1);
    map.updateDoors(4.5 * kCell, 1.5 * kCell, {}, 0.5);
    plasma.advance(map, 0.1);
    ASSERT_EQ(plasma.marks.size(), 1U);
    const auto& mark = plasma.marks.front();
    EXPECT_NEAR(mark.at[0], 6.2 * kCell, 1e-3);
    EXPECT_NEAR(mark.at[1], 0.5 * kCell, 1e-3);
    EXPECT_NEAR(mark.at[2], 1.01 * kCell, 1e-3);
    EXPECT_NEAR(std::abs(mark.normal[2]), 1.0, 1e-6);
    EXPECT_FALSE(plasma.trace(map, from, to)) << "Nothing is left in the opening.";
    const auto open = plasma.trace(map, { 6.2 * kCell, 0.5 * kCell, 1.3 * kCell }, { 6.2 * kCell, 0.5 * kCell, 0.9 * kCell });
    ASSERT_TRUE(open && open->mark);
    EXPECT_TRUE(open->mark->leaf) << "The open leaf takes the shots.";

    // It closes again, and the mark is back where it was.
    for (int i = 0; i < 10; ++i) {
        map.updateDoors(1.5 * kCell, 1.5 * kCell, {}, 0.5);
        plasma.advance(map, 0.1);
    }
    ASSERT_EQ(plasma.marks.size(), 1U);
    for (std::size_t axis = 0; axis < 3; ++axis) EXPECT_NEAR(plasma.marks.front().at[axis], closed->mark->at[axis], 1e-6);
}

TEST_F(CombatTests, ABurnNearACornerStopsAtItsEdge)
{
    std::vector<Cell> cells(3 * 12, 0);
    cells[1 * 12 + 7] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 3, 12));
    Plasma plasma;
    const auto impact = plasma.trace(map, { 6.5 * kCell, 0.5 * kCell, 1.03 * kCell }, { 7.5 * kCell, 0.5 * kCell, 1.03 * kCell });
    ASSERT_TRUE(impact && impact->mark);
    const auto& mark = *impact->mark;
    // One side ends with the wall. The other has the whole radius.
    const auto [low, high] = std::minmax(mark.reach[0], mark.reach[1]);
    EXPECT_LT(low, 0.04 * kCell);
    EXPECT_NEAR(high, mark.radius, 1e-9);

    const auto floor = plasma.trace(map, { 3.5 * kCell, 0.2 * kCell, 1.5 * kCell }, { 4.0 * kCell, -0.2 * kCell, 1.5 * kCell });
    ASSERT_TRUE(floor && floor->mark);
    EXPECT_NEAR(floor->share, 0.5, 1e-9);
    EXPECT_DOUBLE_EQ(floor->mark->normal[1], 1.0);
    const auto away = plasma.trace(map, { 11.8 * kCell, 0.5 * kCell, 1.5 * kCell }, { 12.2 * kCell, 0.5 * kCell, 1.5 * kCell });
    ASSERT_TRUE(away);
    EXPECT_TRUE(away->outside);
    EXPECT_FALSE(away->mark);
}

TEST_F(CombatTests, ABarrelStopsTheShotAndHurtsWhoeverIsNear)
{
    const auto gunnerSprite = spawn(gunner("gunner", 8.5));
    spawn(barrel("barrel", 8.0));
    update();

    EXPECT_DOUBLE_EQ(life.stats.health, 100.0); // Too far from the blast.
    EXPECT_TRUE(combat.actors.front().dead);
    EXPECT_EQ(sprites.get(gunnerSprite)->activeAnimation, "death");
    const auto& info = combat.props.back();
    EXPECT_TRUE(info.consumed);
    EXPECT_TRUE(info.explosionActive);
    EXPECT_FALSE(sprites.get(info.destroyedSpriteIndex)->visible);

    for (int step = 0; step < 10; ++step) {
        combat.advanceAnimations(sprites, kStep);
    }
    EXPECT_FALSE(info.explosionActive);
    EXPECT_TRUE(sprites.get(info.destroyedSpriteIndex)->visible);
}

TEST_F(CombatTests, TheLedgerRemembersTheDeadAndTheDestroyed)
{
    spawn(gunner("gunner", 8.5));
    spawn(barrel("barrel", 8.0));
    update();
    combat.syncPropStates();

    combat.clear();
    sprites.clear();
    spawn(gunner("gunner", 8.5));
    spawn(barrel("barrel", 8.0));
    EXPECT_TRUE(combat.actors.front().dead);
    EXPECT_FALSE(sprites.get(combat.actors.front().spriteIndex)->solidBody);
    EXPECT_FALSE(sprites.get(combat.props.back().spriteIndex)->visible);
    EXPECT_TRUE(sprites.get(combat.props.back().destroyedSpriteIndex)->visible);
    EXPECT_TRUE(combat.actorPositions(sprites).empty()); // The dead do not hold doors open.
}

TEST_F(CombatTests, AnEnemyWithDebrisLeavesItsPiecesWhereItFalls)
{
    auto pieces = std::make_shared<SpriteModel>();
    auto body = std::make_shared<SpriteModel>();
    body->debris = "pieces";
    map.setSpriteModels({ { "enemy", body }, { "pieces", pieces } });
    const auto index = spawn(enemy("cyborg", 4.5));
    const auto remains = combat.props.front().destroyedSpriteIndex;
    ASSERT_NE(sprites.get(remains), nullptr);
    EXPECT_FALSE(sprites.get(remains)->visible);

    sprites.get(index)->x = 6.0 * kCell; // It dies away from its post.
    auto bomb = barrel("bomb", 6.0);
    bomb.explosionDamage = 1000.0;
    spawn(bomb);
    combat.damageProp({ player, map, sprites }, combat.props.back(), 10.0);
    const auto check = [&](std::size_t bodyIndex, std::size_t piecesIndex) {
        EXPECT_TRUE(combat.actors.front().dead);
        EXPECT_FALSE(sprites.get(bodyIndex)->visible);
        EXPECT_TRUE(sprites.get(piecesIndex)->visible);
        EXPECT_EQ(sprites.get(piecesIndex)->model, pieces);
        EXPECT_DOUBLE_EQ(sprites.get(piecesIndex)->x, 6.0 * kCell);
    };
    check(index, remains);
    EXPECT_DOUBLE_EQ(sprites.get(remains)->modelTimeSeconds, 0.0);
    update();

    combat.clear();
    sprites.clear();
    const auto back = spawn(enemy("cyborg", 4.5));
    check(back, combat.props.front().destroyedSpriteIndex);
    EXPECT_GT(sprites.get(combat.props.front().destroyedSpriteIndex)->modelTimeSeconds, 100.0); // Settled.
}

// The barrel plays the node. It is close enough to be noticed, but it hurts nobody.
class PortalTests : public CombatTests {
protected:
    void populate(double nodeColumn)
    {
        auto node = barrel("node", nodeColumn);
        node.explosionDamage = 0.0;
        spawn(node);
        SceneLoader::SpriteInstance rift;
        rift.name = "rift";
        rift.spriteSet = "blast";
        rift.portal = "node";
        rift.xCell = nodeColumn + 1.0;
        rift.yCell = 1.5;
        passage = spawn(rift);
        for (const auto* name : { "first", "second" }) {
            auto alien = enemy(name, nodeColumn + 1.0);
            alien.portal = "node";
            alien.speedCellsPerSecond = 1.0;
            alien.collisionRadiusCells = 0.2;
            aliens.push_back(combat.spawn(alien, looks, map, sprites, kCell, "world", "level").value());
        }
    }

    void play(double seconds)
    {
        for (double time = 0.0; time < seconds; time += kStep) {
            life.stats.health = life.stats.maxHealth;
            update();
        }
    }

    int arrived() const
    {
        return static_cast<int>(std::count_if(aliens.begin(), aliens.end(),
            [this](std::size_t alien) { return sprites.get(alien)->visible; }));
    }

    std::size_t passage = 0;
    std::vector<std::size_t> aliens;
};

TEST_F(PortalTests, EnemiesComeThroughOneAtATimeOnceTheNodeNoticesThePlayer)
{
    populate(5.5);
    EXPECT_FALSE(sprites.get(passage)->visible);
    EXPECT_EQ(arrived(), 0);
    play(1.0);
    EXPECT_TRUE(sprites.get(passage)->visible);
    EXPECT_EQ(arrived(), 0);
    play(1.0);
    EXPECT_EQ(arrived(), 1);
    EXPECT_DOUBLE_EQ(sprites.get(passage)->growth, 1.0);
    play(Portals::kNextArrivalSeconds + 1.0);
    EXPECT_EQ(arrived(), 2);
}

TEST_F(PortalTests, ANodeFarAwayStaysAsleepUntilItIsHit)
{
    populate(9.5);
    play(5.0);
    EXPECT_FALSE(sprites.get(passage)->visible);
    EXPECT_EQ(arrived(), 0);
    combat.props.front().explosiveHitPoints = 100.0;
    play(2.0);
    EXPECT_EQ(arrived(), 1);
}

TEST_F(PortalTests, DestroyingTheNodeClosesThePassage)
{
    populate(5.5);
    play(2.0);
    combat.damageProp({ player, map, sprites }, combat.props.front(), 10.0);
    play(Portals::kNextArrivalSeconds + 2.0);
    EXPECT_FALSE(sprites.get(passage)->visible);
    EXPECT_EQ(arrived(), 1);

    // The same after a visit to another level.
    combat.clear();
    sprites.clear();
    aliens.clear();
    populate(5.5);
    play(Portals::kNextArrivalSeconds + 2.0);
    EXPECT_FALSE(sprites.get(passage)->visible);
    EXPECT_EQ(arrived(), 1);
    EXPECT_DOUBLE_EQ(sprites.get(aliens.front())->growth, 1.0);
}

TEST(PlayerLifeTests, DyingCostsOneLifeUntilTheGameIsOver)
{
    int deaths = 0;
    PlayerLife life;
    life.onDeath = [&deaths] { ++deaths; };
    const auto dieAndWait = [&life] {
        life.stats.health = 10.0;
        life.takeDamage(25.0);
        life.takeDamage(25.0);
        EXPECT_FALSE(life.alive());
        EXPECT_EQ(life.update(PlayerLife::deathFadeSeconds), PlayerLife::Event::None);
        return life.update(PlayerLife::deathHoldSeconds);
    };

    for (int remaining = PlayerLife::initialLives - 1; remaining > 0; --remaining) {
        EXPECT_EQ(dieAndWait(), PlayerLife::Event::RespawnDue);
        EXPECT_EQ(life.livesRemaining, remaining);
        EXPECT_DOUBLE_EQ(life.deathOverlayOpacity(), 220.0 / 255.0);
        life.revive();
    }
    EXPECT_EQ(dieAndWait(), PlayerLife::Event::GameOver);
    EXPECT_TRUE(life.gameOver);
    EXPECT_EQ(deaths, PlayerLife::initialLives);

    life.restart();
    EXPECT_TRUE(life.alive());
    EXPECT_EQ(life.livesRemaining, PlayerLife::initialLives);
}

TEST(PlayerLifeTests, TimeCostsOneEnergyPointEveryFiveMinutes)
{
    PlayerLife life;
    for (int second = 0; second < 299; ++second) {
        life.update(1.0);
    }
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);
    life.update(1.0);
    EXPECT_DOUBLE_EQ(life.stats.health, 99.0);
    life.update(600.0);
    EXPECT_DOUBLE_EQ(life.stats.health, 97.0);
}

TEST(PlayerLifeTests, ImmortalPlayersNeitherDrainNorDie)
{
    PlayerLife life;
    life.immortal = true;
    life.takeDamage(500.0);
    EXPECT_EQ(life.update(1000.0), PlayerLife::Event::None);
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);
    EXPECT_GT(life.damageFlashOpacity(), 0.0);
}

} // namespace

TEST_F(CombatTests, TheDifficultyChangesTheEnemies)
{
    combat.difficulty = Difficulty::NoWayBack;
    spawn(gunner("gunner", 3.5));
    EXPECT_NEAR(combat.actors.front().maxHealth, 30.0 / 0.8, 1e-9);
    update();
    EXPECT_NEAR(life.stats.health, 100.0 - 1.8 * 20.0 / 4.0, 1e-9);

    auto extra = enemy("extra", 6.5);
    extra.fromDifficulty = Difficulty::Veteran;
    combat.difficulty = Difficulty::Commander;
    EXPECT_FALSE(combat.spawn(extra, looks, map, sprites, kCell, "world", "level"));
    combat.difficulty = Difficulty::Veteran;
    EXPECT_TRUE(combat.spawn(extra, looks, map, sprites, kCell, "world", "level"));
}

TEST_F(CombatTests, ThingsLieOnTheFloorOfTheirCell)
{
    WorldMap raised;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 4, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "ground.png"}},
        "blocks": {
            "00": {"floor": {"texture": "01", "height": 0}},
            "01": {"floor": {"texture": "01", "height": -32}},
            "02": {"floor": {"texture": "01", "height": -32}, "ramp": {"uphill": "east", "rise": 32}}
        },
        "cells": [["01", "01", "02", "00"]] })", raised).success);
    const auto put = [&](double column, double offset) {
        auto thing = barrel("barrel", column);
        thing.yCell = 0.5;
        thing.verticalOffsetCells = offset;
        thing.passThroughWalls = true; // As every item is written.
        return *sprites.get(*combat.spawn(thing, looks, raised, sprites, kCell, "world", "level"));
    };
    EXPECT_TRUE(put(0.5, 0.0).followsGround) << "In the ditch.";
    EXPECT_FALSE(put(3.5, 0.0).followsGround) << "On level ground nothing changes.";
    EXPECT_TRUE(put(3.5, 0.0).solidBody);
    EXPECT_FALSE(put(3.5, -8.0).solidBody) << "Under the level, waiting for its scene.";
}

TEST_F(CombatTests, ACartonGivesWayUnderfoot)
{
    const std::string box = R"({"texture": "01", "vertices": [[-0.2, 0, -0.1, 0, 1, 0, 0, 0], [0.2, 0.3, -0.1, 0, 1, 0, 1, 0],
        [0.2, 0.3, 0.1, 0, 1, 0, 1, 1], [-0.2, 0, 0.1, 0, 1, 0, 0, 1]], "indices": [0, 1, 2, 0, 2, 3]})";
    const auto world = [&](const std::string& instance) {
        return R"({"format": "nurcade.world", "version": 3,
            "grid": {"columns": 6, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
            "textures": {"01": {"file": "ground.png"}}, "blocks": {"00": {"floor": {"texture": "01", "height": 0}}},
            "cells": [["00", "00", "00", "00", "00", "00"]], "modelAssets": {"Carton": )" + box + R"(, "Flat": )" + box + R"(},
            "models": [{"asset": "Carton", "xCell": 2.5, "yCell": 0.5, "yawDegrees": 90)" + instance + "}]}";
    };
    const std::string crush = R"(, "crush": {"asset": "Flat", "sound": "crush.wav"})";
    const auto load = [&](WorldMap& level) {
        ASSERT_TRUE(WorldJsonLoader{}.loadFromString(world(crush), level).success);
        combat.enterLevel(level, "level");
    };
    WorldMap level;
    load(level);
    ASSERT_EQ(level.crushables().size(), 1u);
    ASSERT_EQ(level.getModels().size(), 2u);
    EXPECT_LT(level.modelBaseHeight(level.getModels()[1]), -kCell); // The remains wait below.

    const auto stand = [&](WorldMap& where, double column) {
        player.setPos({ column * kCell, 0.5 * kCell });
        combat.update({ player, where, sprites }, kStep);
    };
    // It is turned, so that its narrow side faces the player.
    stand(level, 2.5 - 0.1 - 0.12);
    EXPECT_FALSE(level.isCrushed(0));
    EXPECT_TRUE(played.empty());
    EXPECT_FALSE(level.blocksMovement({ 1.5 * kCell, 0.5 * kCell }, { 3.5 * kCell, 0.5 * kCell }, kCell / 8));
    stand(level, 2.35);
    EXPECT_TRUE(level.isCrushed(0));
    stand(level, 2.5);
    EXPECT_EQ(played, std::vector<std::string>{ "crush.wav" }) << "Only once.";

    // It stays flat for who comes back.
    WorldMap again;
    load(again);
    EXPECT_TRUE(again.isCrushed(0));
    EXPECT_DOUBLE_EQ(*again.crushables()[0].seconds, WorldMap::Crushable::kFoldSeconds + WorldMap::Crushable::kSettleSeconds);

    // An enemy that walks over it does the same.
    combat.ledger.crushed.clear();
    WorldMap third;
    load(third);
    auto walker = enemy("walker", 2.5);
    walker.yCell = 0.5;
    walker.chasePlayer = false;
    ASSERT_TRUE(combat.spawn(walker, looks, third, sprites, kCell, "world", "level"));
    stand(third, 5.5);
    EXPECT_TRUE(third.isCrushed(0));

    WorldMap refused;
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(world(crush + R"(, "collision": true)"), refused).success);
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(world(R"(, "crush": {"asset": "Nothing"})"), refused).success);
}

TEST_F(CombatTests, TheTelescopeReachesWhatItShowsAboveALowWall)
{
    // A wall that hides the legs of the enemy, halfway to it.
    const auto world = [](int top) {
        return R"({"format": "nurcade.world", "version": 3, "raisedFloors": true,
            "grid": {"columns": 10, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
            "textures": {"01": {"file": "ground.png"}},
            "blocks": {"00": {"floor": {"texture": "01", "height": 0}}, "01": {"floor": {"texture": "01", "height": 0},
                "walls": [{"texture": "01", "bottom": 0, "top": )" + std::to_string(top) + R"(, "collision": true,
                    "footprint": {"minX": 0.45, "minZ": 0, "maxX": 0.55, "maxZ": 1}}]}},
            "cells": [["00","00","00","00","00","01","00","00","00","00"]] })";
    };
    WorldMap low, high;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(world(20), low).success);
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(world(60), high).success);
    auto target = enemy("target", 8.5);
    target.yCell = 0.5;
    target.scaleCells = 0.8;
    ASSERT_TRUE(combat.spawn(target, looks, low, sprites, kCell, "world", "level"));
    player.setPos({ 1.5 * kCell, 0.5 * kCell });
    player.faceDegrees(0);
    ViewWeapon rifle;
    rifle.setDamage(10.0);
    rifle.setRangeCells(20.0);
    rifle.setScopeZoom(4.0);
    rifle.setAiming(true);
    ASSERT_TRUE(rifle.aiming());
    EXPECT_FALSE(combat.firePlayerWeapon({ player, high, sprites }, rifle)) << "Behind a high wall it is safe.";
    EXPECT_DOUBLE_EQ(combat.actors.front().health, 30.0);
    EXPECT_TRUE(combat.firePlayerWeapon({ player, low, sprites }, rifle));
    EXPECT_LT(combat.actors.front().health, 30.0);
}

TEST_F(CombatTests, ThePurgeReachesEveryEnemyAndEndsTheFight)
{
    spawn(gunner("near", 3.5));
    spawn(gunner("far", 10.5));
    combat.startPurge({ player, map, sprites });
    ASSERT_TRUE(combat.purging());
    const auto run = [&](double seconds) { for (double t = 0; t < seconds && combat.purging(); t += kStep) update(); };
    run(0.8);
    EXPECT_LE(combat.actors[0].health, 0.0);
    EXPECT_GT(combat.actors[1].health, 0.0) << "The wave is still on its way.";
    run(60.0);
    EXPECT_FALSE(combat.purging());
    EXPECT_LE(combat.actors[1].health, 0.0);
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0) << "Nobody shoots any more.";
}

TEST_F(CombatTests, NobodyFightsDuringATruce)
{
    spawn(gunner("gunner", 3.5));
    combat.startTruce(5.0);
    ASSERT_TRUE(combat.truce());
    for (double t = 0; t < 4.5; t += kStep) update();
    EXPECT_TRUE(combat.truce());
    EXPECT_DOUBLE_EQ(life.stats.health, 100.0);
    EXPECT_DOUBLE_EQ(combat.actors.front().health, 30.0) << "Nobody dies either.";
    for (double t = 0; t < 1.0; t += kStep) update();
    EXPECT_FALSE(combat.truce());
}

namespace {

// A body one cell long that lies ahead of where it stood.
Sprite deadBody(double x, double y)
{
    auto mesh = std::make_shared<WorldModelMesh>();
    SpriteModelRig rig;
    const SpriteModelRig::Bone rest{ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    rig.boneCount = 1;
    rig.clips["death"] = { .seconds = 1, .loop = false, .frames = { { rest }, { rest } } };
    for (int i = 0; i <= 10; ++i) {
        WorldModelVertex vertex{};
        vertex.position = { 0.0f, 0.05f, 0.1f * i };
        mesh->vertices.push_back(vertex);
        rig.influences.push_back({ { 0, 0, 0, 0 }, { 1, 0, 0, 0 } });
    }
    auto model = std::make_shared<SpriteModel>();
    model->mesh = mesh;
    model->rig = rig;
    Sprite body;
    body.model = model;
    body.x = x;
    body.y = y;
    body.scale = 128;
    body.facingRadians = -std::numbers::pi / 2; // Toward the east.
    return body;
}

std::string rampart(bool raised)
{
    return std::string(R"({"format": "nurcade.world", "version": 3, "raisedFloors": )") + (raised ? "true" : "false") + R"(,
        "grid": {"columns": 6, "rows": 3, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01": {"file": "ground.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 0}}, "01": {"floor": {"texture": "01", "height": 128}},
            "02": {"floor": {"texture": "01", "height": 128}, "walls": [{"texture": "01", "bottom": 128, "top": 160,
                "collision": true, "footprint": {"minX": 0.9, "minZ": 0, "maxX": 1, "maxZ": 1}}]}},
        "cells": [["01","01","02","00","00","00"], ["01","01","02","00","00","00"], ["01","01","02","00","00","00"]] })";
}

} // namespace

TEST(BodyFallTests, ABodyAcrossAParapetDropsToTheGroundBelow)
{
    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(rampart(true), map).success);
    ASSERT_TRUE(map.hasRampTerrain());
    auto free = deadBody(1.0 * 128, 1.5 * 128);
    EXPECT_FALSE(BodyFall::plan(map, free)) << "There is room on the rampart.";

    auto body = deadBody(2.6 * 128, 1.5 * 128);
    auto fall = BodyFall::plan(map, body);
    ASSERT_TRUE(fall);
    EXPECT_DOUBLE_EQ(fall->fromHeight, 128);
    EXPECT_DOUBLE_EQ(fall->toHeight, 0);
    EXPECT_GT(fall->to.first, 3 * 128);
    double highest = 0;
    int steps = 1;
    while (fall->advance(map, body, 0.05) && steps < 200) {
        highest = std::max(highest, map.groundHeightAt(body.x, body.y) + body.verticalOffset);
        ++steps;
    }
    EXPECT_LT(steps, 60);
    EXPECT_GT(highest, 160) << "Over the parapet, not through it.";
    EXPECT_DOUBLE_EQ(body.x, fall->to.first);
    EXPECT_DOUBLE_EQ(body.verticalOffset, 0);
}

TEST(BodyFallTests, NothingChangesOnALevelWithoutRaisedFloors)
{
    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(rampart(false), map).success);
    EXPECT_FALSE(map.hasRampTerrain());
    EXPECT_FALSE(BodyFall::plan(map, deadBody(2.6 * 128, 1.5 * 128)));
}
