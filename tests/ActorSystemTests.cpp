#include "ActorSystem.h"
#include "Footing.h"
#include "GuideRoute.h"
#include "GuideYield.h"
#include "LandingIntro.h"
#include "Lifts.h"
#include "Player.h"
#include "SceneLoader.h"
#include "SimulationClock.h"
#include "SpriteCollection.h"
#include "WorldMap.h"
#include "WorldJsonLoader.h"

#include <gtest/gtest.h>
#include <fstream>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <numbers>
#include <set>

namespace {
constexpr Cell kEmpty = 0x0000000000ULL;
constexpr Cell kWall = 0x0000000001ULL;
constexpr Cell kTransparentWall = 0x0000000001000000ULL;

WorldMap makeOpenMap()
{
    const Cell cells[] = {
        kEmpty, kEmpty, kEmpty, kEmpty,
        kEmpty, kEmpty, kEmpty, kEmpty,
        kEmpty, kEmpty, kEmpty, kEmpty,
    };

    WorldMap map;
    EXPECT_TRUE(map.setCells(cells, 3, 4));
    map.resizeCell(64, 64);
    return map;
}

WorldMap makeBlockedMap()
{
    const Cell cells[] = {
        kEmpty, kEmpty, kWall, kEmpty,
        kEmpty, kEmpty, kWall, kEmpty,
        kEmpty, kEmpty, kWall, kEmpty,
    };

    WorldMap map;
    EXPECT_TRUE(map.setCells(cells, 3, 4));
    map.resizeCell(64, 64);
    return map;
}

WorldMap makeTransparentBlockedMap()
{
    const Cell cells[] = {
        kEmpty, kEmpty, kTransparentWall, kEmpty,
        kEmpty, kEmpty, kTransparentWall, kEmpty,
        kEmpty, kEmpty, kTransparentWall, kEmpty,
    };

    WorldMap map;
    EXPECT_TRUE(map.setCells(cells, 3, 4));
    map.resizeCell(64, 64);
    return map;
}

Sprite makeActorSprite()
{
    Sprite sprite;
    sprite.x = 96.0;
    sprite.y = 96.0;
    sprite.collisionRadius = 8.0;
    sprite.frames = DirectionalSpriteFrames({ { 1 } });
    sprite.animations = {
        SpriteAnimationClip("idle", DirectionalSpriteFrames({ { 2 } }), {}, 160.0, true),
        SpriteAnimationClip("walk", DirectionalSpriteFrames({ { 3 } }), {}, 120.0, true),
        SpriteAnimationClip("death", DirectionalSpriteFrames({ { 4 } }), {}, 120.0, false),
    };
    sprite.setAnimation("idle");
    return sprite;
}

SpriteActor makeChasingActor()
{
    SpriteActor actor;
    actor.spriteIndex = 0;
    actor.speedCellsPerSecond = 1.0;
    actor.detectionRadiusCells = 4.0;
    actor.stoppingDistanceCells = 0.5;
    actor.collidesWithWorld = true;
    return actor;
}
}

TEST(ActorSystemTests, PlayerAndActorTravelSameDistanceAtDifferentFrameRates)
{
    for (const int framesPerSecond : { 20, 60, 144 }) {
        SCOPED_TRACE(framesPerSecond);
        auto map = makeOpenMap();
        Player walker(32, 32, 60, 60, 40);
        walker.setAlpha(-walker.degHalfVisual());
        Player target(224, 96, 60, 60, 40);
        SpriteCollection sprites;
        sprites.add(makeActorSprite());
        std::vector<SpriteActor> actors = { makeChasingActor() };
        SimulationClock simulation;
        for (int frame = 0; frame < framesPerSecond; ++frame) {
            const auto steps = simulation.advance(1.0 / framesPerSecond);
            for (int step = 0; step < steps; ++step) {
                walker.moveTo(2, map);
                ActorSystem{}.update(target, sprites, map, actors, SimulationClock::stepSeconds);
            }
        }
        EXPECT_NEAR(152.0, walker.getPosition().first, 1e-6);
        EXPECT_NEAR(160.0, sprites.all()[0].x, 1e-6);
    }

    SimulationClock simulation;
    EXPECT_EQ(6, simulation.advance(1.0));
    EXPECT_EQ(0, simulation.advance(0.0));
}

TEST(ActorSystemTests, SweptMovementStopsAtWallEvenIfTheDestinationIsClear)
{
    auto map = makeBlockedMap();
    Player target(224, 96, 60, 60, 40);
    Player walker(96, 96, 60, 60, 40);
    walker.setAlpha(-walker.degHalfVisual());
    walker.moveTo(128, map);
    EXPECT_DOUBLE_EQ(96.0, walker.getPosition().first);

    SpriteCollection sprites;
    sprites.add(makeActorSprite());
    auto actor = makeChasingActor();
    actor.speedCellsPerSecond = 4;
    std::vector<SpriteActor> actors = { actor };
    ActorSystem{}.update(target, sprites, map, actors, 1.0);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_TRUE(map.blocksLineOfSight({ 96, 96 }, { 224, 96 }));
    EXPECT_FALSE(makeTransparentBlockedMap().blocksLineOfSight({ 96, 96 }, { 224, 96 }));
}

TEST(ActorSystemTests, BodiesCannotCrossEvenInOneLargeStep)
{
    auto map = makeOpenMap();
    SpriteCollection sprites;
    auto body = makeActorSprite();
    body.solidBody = true;
    auto guide = sprites.add(body);
    body.x = 160;
    auto enemy = sprites.add(body);
    sprites.setPlayerBody({32, 96}, 8);
    EXPECT_FALSE(sprites.move(guide, -80, 0, map));
    EXPECT_FALSE(sprites.move(guide, 112, 0, map));
    EXPECT_FALSE(sprites.move(enemy, -112, 0, map));
    EXPECT_TRUE(sprites.bodyBlocksPath({32, 96}, {224, 96}, 8));
    EXPECT_FALSE(sprites.bodyBlocksPath({32, 80}, {224, 80}, 8));
    EXPECT_TRUE(sprites.move(guide, 0, 32, map));
    EXPECT_FALSE(sprites.bodyBlocksPath({32, 96}, {128, 96}, 8));
    sprites.get(enemy)->solidBody = false;
    EXPECT_FALSE(sprites.bodyBlocksPath({32, 96}, {224, 96}, 8));
    EXPECT_FALSE(sprites.bodyBlocksPath({96, 130}, {96, 150}, 8));
    EXPECT_TRUE(sprites.bodyBlocksPath({96, 130}, {96, 100}, 8));
}

TEST(ActorSystemTests, SolidSceneryStopsAttacksAndVisualAggression)
{
    auto map = makeOpenMap();
    map.setColumns({ { 160, 96, 12, 64, 1, true } });
    EXPECT_TRUE(map.blocksMovement({145, 96}, {145, 96}, 8));
    EXPECT_FALSE(map.blocksMovement({145, 96}, {135, 96}, 8));
    EXPECT_TRUE(map.blocksAttack({96, 96}, {224, 96}));
    EXPECT_FALSE(map.blocksAttack({96, 70}, {224, 70}));
    Player target(224, 96, 60, 60, 40);
    SpriteCollection sprites;
    sprites.add(makeActorSprite());
    std::vector<SpriteActor> enemies = { makeChasingActor() };
    enemies.front().attackDamage = 10;
    ActorSystem{}.update(target, sprites, map, enemies, 0.1);
    EXPECT_EQ(ActorState::Idle, enemies.front().state);
    map.setColumns({});
    ActorSystem{}.update(target, sprites, map, enemies, 0.1);
    EXPECT_EQ(ActorState::Chasing, enemies.front().state);
}

TEST(ActorSystemTests, GuideCentersOnTransparentDoorAndWaitsForItToOpen)
{
    auto map = makeBlockedMap();
    nu::rcade::BlockDefinition door;
    door.door.enabled = true;
    door.walls.emplace_back(1, 0, 64, nu::rcade::WallSpanKind::Transparent, true);
    door.walls.front().footprint = nu::rcade::WallFootprint{0.39f, 0, 0.61f, 1};
    map.setBlockDefinition(1, door);
    map.setBlockId(1, 2, 1);
    using Policy = WorldMap::DoorPolicy;
    EXPECT_TRUE(map.blocksMovement({96, 96}, {224, 96}, 7, Policy::GuideStep));
    const auto path = guideRoute(map, {96, 78}, {224, 78}, 7);
    ASSERT_GT(path.size(), 1u);
    map.forceDoorOpenAt(1, 2);
    EXPECT_FALSE(map.blocksMovement({96, 78}, {224, 78}, 7));
    EXPECT_TRUE(map.blocksMovement({96, 78}, {224, 78}, 7, Policy::GuideStep));
    EXPECT_FALSE(map.blocksMovement({96, 96}, {224, 96}, 7, Policy::GuideStep));
    WorldMap::Point2d here{96, 78};
    for (auto next : path) {
        EXPECT_FALSE(map.blocksMovement(here, next, 7, Policy::GuideStep));
        here = next;
    }
}

TEST(ActorSystemTests, GuideBoardsOnFreeSideAndLeavesCentralExitClear)
{
    for (auto direction : { WorldMap::Point2d{0,-1}, {1,0}, {0,1}, {-1,0} }) {
        GuideLift lift{{160, 160}, direction, 64};
        for (double sign : { -1.0, 1.0 }) {
            const auto waiting = lift.outside(1, sign);
            EXPECT_FALSE(lift.contains(waiting));
            EXPECT_FALSE(lift.readyToDepart(lift.outside(0, sign)));
            EXPECT_FALSE(lift.readyToDepart(lift.outside(0.48, 0)));
            EXPECT_EQ(lift.boardingSide(lift.center, waiting), sign);
            EXPECT_EQ(lift.boardingSide(lift.outside(0.4, sign * 0.2), waiting), -sign);
            const auto seat = lift.seat(sign);
            EXPECT_TRUE(lift.readyToDepart(seat));
            // Player and guide radii plus clearance for a slightly off-center exit.
            EXPECT_GT(sign * lift.side(seat), 0.125 + 0.107 + 0.05);
            EXPECT_LT(std::abs(lift.side(seat)) + 0.107, 0.5);
        }
    }
}

TEST(ActorSystemTests, GuideLeavesLiftAndItsApproachClear)
{
    for (auto direction : { WorldMap::Point2d{0,-1}, {1,0}, {0,1}, {-1,0} }) {
        GuideLift lift{{160, 160}, direction, 64};
        EXPECT_TRUE(lift.blocks(lift.outside(2, 0), lift.center, 7));
        EXPECT_TRUE(lift.blocks(lift.outside(1, -1), lift.outside(1, 1), 7));
        EXPECT_FALSE(lift.blocks(lift.outside(2, 0.85), lift.outside(1.2, 0.85), 7));
    }
}

TEST(ActorSystemTests, GuidePlansThroughUnlockedDoorsButStillWaitsForOpening)
{
    auto map = makeBlockedMap();
    nu::rcade::BlockDefinition door;
    door.door.enabled = true;
    door.door.requiredKey = "green";
    map.setBlockDefinition(1, door);
    map.setBlockId(1, 2, 1);
    EXPECT_TRUE(guideRoute(map, {96, 96}, {224, 96}).empty());
    map.setDoorKeyring({ "green" });
    EXPECT_FALSE(guideRoute(map, {96, 96}, {224, 96}).empty());
    EXPECT_TRUE(map.blocksMovement({96, 96}, {224, 96}, 8));
}

const std::filesystem::path kDemo = NURCADE_REPO_DIR "/res/worlds/demo_embedded";

// Everybody stands in a free place, and what hangs on a wall touches it.
void expectTidyLevels(const nlohmann::json& world)
{
    // The victims are in the wreck and against it. The patients are in bed and on the chairs, the robot in the lift.
    static const std::set<std::string> resting{ "cyborg_pilot", "fallen_scientist", "guide_robot", "patient_lying_man",
        "patient_lying_woman", "patient_sitting" };
    // A wall is thinner than its cell, so the border of the cell is not its face.
    static const std::set<std::string> hung{ "Alien growth", "Blackboard", "Blood on a wall", "Drinking fountain",
        "Emergency sign", "Fire extinguisher", "Hospital poster", "Isolation sign", "Medicine cabinet", "Morgue drawers",
        "Morgue sign", "New cases", "Notice board", "Painting a", "Painting b", "Plasma mark on a wall", "Poster a", "Poster b",
        "Quarantine sign", "School bleachers", "School lockers", "Sewer lamp", "Sewer pipes", "Surgery sign", "Wall bars",
        "X-ray panel" };
    for (const auto& layer : world.at("layers")) {
        WorldMap level;
        ASSERT_TRUE(WorldJsonLoader{}.loadFromDocument(world, level, layer.at("id")).success);
        const double cell = level.getCellDx();
        for (const auto& sprite : layer.at("spriteInstances")) {
            const auto set = sprite.at("spriteSet").get<std::string>();
            if (resting.count(set)) {
                continue;
            }
            const WorldMap::Point2d at{ sprite.at("xCell").get<double>() * cell, sprite.at("yCell").get<double>() * cell };
            EXPECT_FALSE(level.blocksMovement(at, at, 0.15 * cell)) << layer.at("id") << " " << sprite.at("name");
        }

        for (const auto& model : layer.at("models")) {
            const auto asset = model.at("asset").get<std::string>();
            if (!hung.count(asset)) {
                continue;
            }
            double back = 0.0;
            for (const auto& vertex : world.at("modelAssets").at(asset).at("vertices")) {
                back = std::min(back, vertex.at(2).get<double>());
            }
            const auto yaw = model.at("yawDegrees").get<double>() * std::numbers::pi / 180.0;
            const auto behind = back * model.value("scaleCells", 1.0) - 0.03;
            const WorldMap::Point2d at{ (model.at("xCell").get<double>() - std::sin(yaw) * behind) * cell,
                (model.at("yCell").get<double>() + std::cos(yaw) * behind) * cell };
            EXPECT_TRUE(level.blocksMovement(at, at, 0.02 * cell))
                << layer.at("id") << " " << asset << " " << model.at("xCell") << " " << model.at("yCell");
        }
    }
}

TEST(ActorSystemTests, TheExtinguishersAreAsTallAsRealOnes)
{
    for (const auto* file : { "school.world.json" }) {
        std::ifstream stream(kDemo / file);
        const auto world = nlohmann::json::parse(stream);
        double bottom = 1.0;
        double top = 0.0;
        for (const auto& vertex : world.at("modelAssets").at("Fire extinguisher").at("vertices")) {
            bottom = std::min(bottom, vertex[1].get<double>());
            top = std::max(top, vertex[1].get<double>());
        }
        int found = 0;
        for (const auto& level : world.at("layers")) {
            for (const auto& model : level.at("models")) {
                if (model.at("asset") == "Fire extinguisher") {
                    ++found;
                    const auto metres = 2.6 * model.at("scaleCells").get<double>() * (top - bottom);
                    EXPECT_GT(metres, 0.4) << file;
                    EXPECT_LT(metres, 1.1) << file;
                }
            }
        }
        EXPECT_GT(found, 0) << file;
    }
}

TEST(ActorSystemTests, TheSchoolIsCrossedThroughCorridorsWithoutAWayBack)
{
    std::ifstream stream(kDemo / "school.world.json");
    const auto world = nlohmann::json::parse(stream);
    EXPECT_FALSE(world.at("mission").contains("nextWorld"));
    EXPECT_TRUE(world.at("landingIntroApproach").contains("crash"));
    EXPECT_TRUE(world.contains("landingIntroAftermath"));
    EXPECT_FALSE(world.contains("landingIntroRamp"));
    Lifts lifts;
    lifts.load(world);
    EXPECT_TRUE(lifts.transitions().empty());

    const auto load = [&world](WorldMap& map, const std::string& layer) {
        ASSERT_TRUE(WorldJsonLoader{}.loadFromDocument(world, map, layer).success) << layer;
    };
    auto id = world.at("startLayer").get<std::string>();
    auto map = std::make_unique<WorldMap>();
    load(*map, id);
    const double cell = map->getCellDx();
    const auto start = readPlayerStart(world.at("playerStart"), {});
    WorldMap::Point2d place{ start.xCell * cell, start.yCell * cell };
    std::size_t levels = 1;
    for (const auto* passage = lifts.passageFrom(id); passage; passage = lifts.passageFrom(id), ++levels) {
        ASSERT_LT(levels, 10u);
        SCOPED_TRACE(id);
        const auto middle = [&](int row, int column) {
            return WorldMap::Point2d{ (column + passage->columns * 0.5) * cell, (row + passage->rows * 0.5) * cell };
        };
        EXPECT_FALSE(guideRoute(*map, place, middle(passage->row, passage->column)).empty());
        const bool hatch = passage->entranceRow < 0; // Nothing closes behind who climbs down.
        const auto* entrance = map->blockDefinition(map->blockIdAt(passage->entranceRow, passage->entranceColumn));
        ASSERT_TRUE(hatch || (entrance && entrance->door.enabled));

        auto next = std::make_unique<WorldMap>();
        load(*next, passage->toLayer);
        // Both levels show the same corridor, between two doors that never open on the wrong side.
        const auto wallsAt = [](const WorldMap& level, int row, int column) {
            const auto* block = level.blockDefinition(level.blockIdAt(row, column));
            return block ? block->walls.size() : std::size_t{ 0 };
        };
        for (int row = 0; row < passage->rows; ++row) {
            for (int column = 0; column < passage->columns; ++column) {
                EXPECT_EQ(wallsAt(*map, passage->row + row, passage->column + column),
                    wallsAt(*next, passage->arrivalRow + row, passage->arrivalColumn + column));
            }
        }
        const int column = passage->entranceColumn;
        const auto opens = [](const WorldMap& level, int row, int at) {
            return level.blockDefinition(level.blockIdAt(row, at))->door.enabled;
        };
        const int shift = passage->arrivalRow - passage->row;
        if (!hatch) {
            EXPECT_FALSE(opens(*map, passage->row - 1, column));
            EXPECT_TRUE(opens(*next, passage->arrivalRow - 1, column));
            EXPECT_FALSE(opens(*next, passage->entranceRow + shift, column));
        }
        place = middle(passage->arrivalRow, passage->arrivalColumn);
        id = passage->toLayer;
        map = std::move(next);
    }
    EXPECT_EQ(world.at("layers").size(), levels);
    const auto& goal = world.at("gameGoal");
    EXPECT_EQ(id, goal.at("layer").get<std::string>());
    EXPECT_FALSE(guideRoute(*map, place,
        { (goal.at("column").get<int>() + 0.5) * cell, (goal.at("row").get<int>() + 0.5) * cell }).empty());

    expectTidyLevels(world);
}

TEST(ActorSystemTests, GuideStepsAwayFromAnApproachingPlayer)
{
    GuideYield yield(64.0);
    const auto anywhere = [](auto, auto) { return true; };
    EXPECT_FALSE(yield.retreat({ 0, 0 }, anywhere)) << "There is no player to avoid yet.";

    // The player walks east, straight at the guide.
    for (int i = 0; i <= 60; ++i) yield.observe({ i * 2.0, 100 }, 1.0 / 60);
    const GuideYield::Point guide{ 160, 100 };
    EXPECT_TRUE(yield.inTheWay(guide, 4.5));
    EXPECT_FALSE(yield.inTheWay({ 160, 130 }, 4.5)) << "It is already beside the way.";
    const auto aside = yield.retreat(guide, anywhere);
    ASSERT_TRUE(aside);
    EXPECT_FALSE(yield.inTheWay(*aside, 4.5));

    // A corridor leaves only the way back, a dead end nothing at all.
    const auto corridor = yield.retreat(guide, [](auto, auto to) { return std::abs(to.second - 100) < 1; });
    ASSERT_TRUE(corridor);
    EXPECT_GT(corridor->first, guide.first);
    EXPECT_FALSE(yield.retreat(guide, [](auto, auto) { return false; }));

    // A lift moves the player. That is not a speed.
    yield.observe({ 2000, 100 }, 1.0 / 60);
    EXPECT_DOUBLE_EQ(0, yield.playerSpeed());
}

TEST(ActorSystemTests, RampsCanBeLeftEverywhereAndClimbedWhereTheyAreLow)
{
    // Two slopes and a landing in the middle row, 32 units high. One eighth of a cell is 16.
    constexpr auto world = R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 5, "rows": 3, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01": {"file": "floor.png"}},
        "blocks": {
            "00": {"floor": {"texture": "01", "height": 0}},
            "01": {"floor": {"texture": "01", "height": 0}, "ramp": {"uphill": "east", "rise": 32}},
            "02": {"floor": {"texture": "01", "height": 32}},
            "03": {"floor": {"texture": "01", "height": 0}, "ramp": {"uphill": "west", "rise": 32}},
            "04": {"floor": {"texture": "01", "height": 12}}
        },
        "cells": [["00","00","00","00","00"], ["00","01","02","03","04"], ["00","00","00","00","00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    const auto blocked = [&map](WorldMap::Point2d from, WorldMap::Point2d to) { return map.blocksMovement(from, to, 16); };

    // Over the top along the slopes, both ways.
    EXPECT_FALSE(blocked({ 100, 192 }, { 320, 192 }));
    EXPECT_FALSE(blocked({ 320, 192 }, { 100, 192 }));
    EXPECT_FALSE(blocked({ 500, 192 }, { 320, 192 }));
    // The landing is a wall from below and a ledge from above, on both sides.
    for (const auto outside : { 64.0, 320.0 }) {
        EXPECT_TRUE(blocked({ 320, outside }, { 320, 192 }));
        EXPECT_FALSE(blocked({ 320, 192 }, { 320, outside }));
    }
    // After the fall, right below the ledge, only the way back up is closed.
    EXPECT_FALSE(blocked({ 320, 125 }, { 330, 125 }));
    EXPECT_FALSE(blocked({ 320, 125 }, { 320, 115 }));
    EXPECT_TRUE(blocked({ 320, 125 }, { 320, 130 }));
    // The side of a slope is open where it is low.
    EXPECT_FALSE(blocked({ 160, 100 }, { 160, 160 }));
    EXPECT_TRUE(blocked({ 240, 100 }, { 240, 160 }));
    EXPECT_FALSE(blocked({ 240, 160 }, { 240, 100 }));
    EXPECT_FALSE(blocked({ 576, 100 }, { 576, 160 })) << "A low step.";
    // A route leaves some margin: 12 units are fine for the player and too many for the plan.
    EXPECT_FALSE(blocked({ 176, 100 }, { 176, 160 }));
    EXPECT_TRUE(map.blocksMovement({ 176, 100 }, { 176, 160 }, 16, WorldMap::DoorPolicy::PlanRoute));
    EXPECT_FALSE(map.blocksMovement({ 100, 192 }, { 320, 192 }, 16, WorldMap::DoorPolicy::PlanRoute));

    // The eyes do not jump down with the feet.
    Player player(320, 125, 60, 320, 200, 0, 0.5);
    softenStep(player, map, { 320, 135 });
    EXPECT_DOUBLE_EQ(0.75, player.getCenterProj());
    softenStep(player, map, { 320, 120 });
    EXPECT_DOUBLE_EQ(0.75, player.getCenterProj());
}

TEST(ActorSystemTests, ShotsPassOverFurnitureLowerThanTheEyes)
{
    using namespace nu::rcade;
    auto map = makeOpenMap();
    auto mesh = std::make_shared<WorldModelMesh>();
    for (const auto& [x, y] : { std::pair{ -0.2f, 0.0f }, { 0.2f, 0.0f }, { 0.2f, 1.0f } }) {
        for (const auto z : { -0.2f, 0.2f }) {
            WorldModelVertex vertex{};
            vertex.position = { x, y, z };
            mesh->vertices.push_back(vertex);
        }
    }
    mesh->indices = { 0, 1, 2, 3, 4, 5 };
    const auto place = [&](double height, double elevation) {
        WorldModel model{ mesh, 160, 96, 0, height, true };
        model.elevation = elevation;
        map.setModels({ model });
        EXPECT_TRUE(map.blocksMovement({ 96, 96 }, { 224, 96 }, 8));
        return map.blocksAttack({ 96, 96 }, { 224, 96 });
    };
    const auto cell = static_cast<double>(map.getCellDy());
    EXPECT_FALSE(place(cell * 0.45, 0));
    EXPECT_TRUE(place(cell * 0.6, 0));
    EXPECT_TRUE(place(cell * 0.45, cell * 0.2));
}

TEST(ActorSystemTests, ActorSoundsFadeToSilenceAtFourCells)
{
    WorldMap map;
    const Cell cells[32]{};
    ASSERT_TRUE(map.setCells(cells, 1, 32));
    map.resizeCell(64, 64);
    using Sound = WorldMap::ActorSound;
    EXPECT_DOUBLE_EQ(0.75, map.actorSoundGain({ 32, 32 }, { 96, 32 }, Sound::Speech));
    EXPECT_DOUBLE_EQ(0.0, map.actorSoundGain({ 32, 32 }, { 288, 32 }, Sound::Speech));
    // Gunfire carries through a whole hall.
    EXPECT_DOUBLE_EQ(0.5625, map.actorSoundGain({ 32, 32 }, { 480, 32 }, Sound::Shot));
    EXPECT_DOUBLE_EQ(0.25, map.actorSoundGain({ 32, 32 }, { 928, 32 }, Sound::Shot));
    EXPECT_DOUBLE_EQ(0.0, map.actorSoundGain({ 32, 32 }, { 1824, 32 }, Sound::Shot));
    EXPECT_DOUBLE_EQ(1.0, map.actorSoundGain({ 32, 32 }, { 32, 32 }));
    EXPECT_DOUBLE_EQ(0.25, map.actorSoundGain({ 32, 32 }, { 160, 32 }));
    EXPECT_DOUBLE_EQ(0.0, map.actorSoundGain({ 32, 32 }, { 288, 32 }));
    EXPECT_DOUBLE_EQ(0.0, map.actorSoundGain({ 32, 32 }, { 352, 32 }));
    EXPECT_DOUBLE_EQ(0.0, makeBlockedMap().actorSoundGain({ 96, 96 }, { 224, 96 }));
}

TEST(ActorSystemTests, BarriersStopHostileActorsAndSoundUntilDoorOpens)
{
    using namespace nu::rcade;
    auto map = makeOpenMap();
    map.setBlockId(1, 2, 1);
    auto check = [&](bool blocked) {
        EXPECT_EQ(blocked, map.blocksAttack({96, 96}, {224, 96}));
        for (auto kind : { WorldMap::ActorSound::Local, WorldMap::ActorSound::Speech, WorldMap::ActorSound::Shot }) {
            EXPECT_EQ(blocked, map.actorSoundGain({ 96, 96 }, { 224, 96 }, kind) == 0.0);
        }
        EXPECT_EQ(blocked, map.actorSoundGain({ 224, 96 }, { 96, 96 }) == 0.0);
        Player target(224, 96, 60, 60, 40);
        SpriteCollection sprites;
        sprites.add(makeActorSprite());
        auto actor = makeChasingActor();
        actor.attackDamage = 10.0;
        actor.collidesWithWorld = false;
        actor.speedCellsPerSecond = 4;
        actor.noiseAlertSecondsRemaining = 6.0;
        std::vector<SpriteActor> actors = { actor };
        ActorSystem{}.update(target, sprites, map, actors, 1.0);
        EXPECT_EQ(blocked, sprites.all().front().x < 128.0);
    };

    BlockDefinition diagonal;
    diagonal.wallSegments.push_back({ { 0, 0 }, { 1, 1 }, 0, 64, 1, true });
    map.setBlockDefinition(1, diagonal);
    check(true);

    BlockDefinition panel;
    panel.walls.emplace_back(1, 0, 64, WallSpanKind::Transparent, true);
    panel.walls.front().footprint = WallFootprint{ 0.45f, 0, 0.55f, 1 };
    map.setBlockDefinition(1, panel);
    EXPECT_FALSE(map.blocksLineOfSight({ 96, 96 }, { 224, 96 }));
    check(true);

    panel.walls.front().kind = WallSpanKind::Solid;
    panel.door.enabled = true;
    map.setBlockDefinition(1, panel);
    check(true);
    map.forceDoorOpenAt(1, 2);
    check(false);
    map.forceDoorClosingAt(1, 2, 2.0);
    check(true);
}

TEST(ActorSystemTests, AnOpenDoorIsAsWideAsItLooks)
{
    using namespace nu::rcade;
    const auto frame = std::make_shared<Texture>(64, 64);
    frame->setHasAlpha(true);
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            frame->setPixel(x, y, y < 8 || x < 16 || x >= 48 ? 0xff808080 : 0);
        }
    }
    EXPECT_FLOAT_EQ(0.25f, WorldMap::visibleFrameInset(*frame));
    Texture glass(64, 64);
    glass.setHasAlpha(true);
    EXPECT_FLOAT_EQ(0.0f, WorldMap::visibleFrameInset(glass));

    auto map = makeOpenMap();
    map.setBlockId(1, 2, 1);
    BlockDefinition door;
    door.walls.emplace_back(1, 0, 64, WallSpanKind::Transparent, true);
    door.door.enabled = true;
    door.door.animationTextureKeys = { 1, 2 };
    map.applyTextureToPanel(2, frame);
    for (const bool thin : { true, false }) {
        SCOPED_TRACE(thin);
        door.walls.front().footprint = thin ? std::optional(WallFootprint{ 0.45f, 0, 0.55f, 1 }) : std::nullopt;
        map.setBlockDefinition(1, door);
        map.forceDoorClosingAt(1, 2, 5.0);
        EXPECT_TRUE(map.blocksMovement({ 120, 96 }, { 200, 96 }, 8));
        map.forceDoorOpenAt(1, 2);
        // The cell goes from 64 to 128, its opening from 80 to 112.
        for (const auto& [y, blocked] : { std::pair{ 70, true }, { 78, true }, { 90, false }, { 96, false }, { 102, false }, { 114, true } }) {
            const auto line = static_cast<double>(y);
            EXPECT_EQ(blocked, map.blocksMovement({ 118, line }, { 202, line }, 8)) << y;
            EXPECT_EQ(blocked, map.blocksLineOfSight({ 100, line }, { 220, line })) << y;
            EXPECT_EQ(blocked, map.blocksAttack({ 100, line }, { 220, line })) << y;
        }
        // Large enemies fit too.
        EXPECT_FALSE(map.blocksMovement({ 100, 96 }, { 220, 96 }, 18));

        // Whoever walks into the edge of the opening slides through it.
        Player walker(110, 82, 60, 60, 40);
        walker.faceDegrees(0);
        for (int step = 0; step < 60; ++step) walker.moveTo(2, map);
        EXPECT_GT(walker.getPosition().first, 200);
        Player outside(110, 70, 60, 60, 40);
        outside.faceDegrees(0);
        for (int step = 0; step < 60; ++step) outside.moveTo(2, map);
        EXPECT_LT(outside.getPosition().first, 160);
    }
}

TEST(ActorSystemTests, OpeningDemoSoldiersCannotChaseThroughGalleryWall)
{
    const auto path = std::string(NURCADE_REPO_DIR) + "/res/worlds/demo_embedded/demo.world.json";
    WorldMap map;
    const auto world = WorldJsonLoader{}.loadFromFile(path, map);
    ASSERT_TRUE(world.success);
    ASSERT_EQ("level_1", world.activeLayerId);
    const auto loaded = SceneLoader{}.loadFromFile(path, world.activeLayerId);
    ASSERT_TRUE(loaded.success);

    int soldiers = 0;
    for (const auto& instance : loaded.scene.spriteInstances) {
        if (!instance.name.starts_with("soldier_gallery_patrol_")) {
            continue;
        }
        SCOPED_TRACE(instance.name);
        ASSERT_FALSE(instance.passThroughWalls);
        ++soldiers;
        const auto startX = instance.xCell * map.getCellDx();
        const auto startY = instance.yCell * map.getCellDy();
        // The entire south side of this corridor is a wall. Bait the soldier from behind it.
        Player target(static_cast<int>(startX), static_cast<int>(9.5 * map.getCellDy()), 60, 60, 40);
        Sprite sprite;
        sprite.x = startX;
        sprite.y = startY;
        sprite.collisionRadius = instance.collisionRadiusCells * map.getCellDx();
        const auto footprint = sprite.collisionRadius;
        SpriteCollection sprites;
        sprites.add(std::move(sprite));
        SpriteActor actor;
        actor.chasePlayer = instance.chasePlayer;
        actor.speedCellsPerSecond = instance.speedCellsPerSecond;
        actor.detectionRadiusCells = instance.detectionRadiusCells;
        actor.patrolRadiusCells = instance.patrolRadiusCells;
        actor.patrolCircuit = instance.patrolCircuit;
        actor.stoppingDistanceCells = instance.stoppingDistanceCells;
        actor.noiseAlertSecondsRemaining = 6.0;
        std::vector<SpriteActor> actors = { actor };
        for (int step = 0; step < 300; ++step) {
            ActorSystem{}.update(target, sprites, map, actors, SimulationClock::stepSeconds);
            const auto& position = sprites.all().front();
            ASSERT_LT(position.y + footprint, 8.0 * map.getCellDy());
        }
        EXPECT_GT(sprites.all().front().y, startY);
    }
    EXPECT_EQ(2, soldiers);
}

TEST(ActorSystemTests, ChasingActorMovesTowardPlayer)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    std::vector<SpriteActor> actors = { makeChasingActor() };
    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    ASSERT_EQ(1u, sprites.all().size());
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Chasing, actors[0].state);
    EXPECT_EQ("walk", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, ChasingActorStopsAtStoppingDistance)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 120.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    std::vector<SpriteActor> actors = { makeChasingActor() };
    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Idle, actors[0].state);
    EXPECT_EQ("idle", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, ChasingActorPlaysAttackAtStoppingDistance)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 120.0, 96.0 });

    auto sprite = makeActorSprite();
    sprite.animations.push_back(
        SpriteAnimationClip("attack", DirectionalSpriteFrames({ { 4 } }), {}, 110.0, true));
    SpriteCollection sprites;
    sprites.add(sprite);

    std::vector<SpriteActor> actors = { makeChasingActor() };
    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_EQ(ActorState::Idle, actors[0].state);
    EXPECT_EQ("attack", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, RangedActorStopsWhileBurstIsActive)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    auto sprite = makeActorSprite();
    sprite.animations.push_back(
        SpriteAnimationClip("attack", DirectionalSpriteFrames({ { 4 } }), {}, 110.0, true));

    SpriteCollection sprites;
    sprites.add(sprite);

    auto actor = makeChasingActor();
    actor.rangedAttack = true;
    actor.attackBurstShotsRemaining = 2;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Attacking, actors[0].state);
    EXPECT_EQ("attack", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, ChasingActorRespectsSolidWallCollision)
{
    auto map = makeBlockedMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    std::vector<SpriteActor> actors = { makeChasingActor() };
    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Idle, actors[0].state);
}

TEST(ActorSystemTests, ChasingActorCanPassThroughWallsWhenConfigured)
{
    auto map = makeBlockedMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.collidesWithWorld = false;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Chasing, actors[0].state);
}

TEST(ActorSystemTests, IdleActorDoesNotStartChaseInsideHysteresisBand)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 192.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.detectionRadiusCells = 1.0;
    actor.engagementHysteresisCells = 1.0;
    actor.patrolCircuit = true;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_EQ(ActorState::Patrolling, actors[0].state);
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
}

TEST(ActorSystemTests, NoiseAlertStartsChaseBeyondDetectionRadius)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.detectionRadiusCells = 1.0;
    actor.noiseAlertSecondsRemaining = 2.0;
    actor.noiseAlertRadiusCells = 3.0;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_EQ(ActorState::Chasing, actors[0].state);
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ("walk", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, ExpiredNoiseAlertDoesNotStartChase)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.detectionRadiusCells = 1.0;
    actor.noiseAlertSecondsRemaining = 0.05;
    actor.noiseAlertRadiusCells = 3.0;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 0.1);

    EXPECT_EQ(ActorState::Idle, actors[0].state);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ("idle", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, ChasingActorKeepsChaseInsideHysteresisBand)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 192.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.state = ActorState::Chasing;
    actor.detectionRadiusCells = 1.0;
    actor.engagementHysteresisCells = 1.0;
    actor.patrolCircuit = true;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_EQ(ActorState::Chasing, actors[0].state);
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
}

TEST(ActorSystemTests, ActorIgnoresPlayerOutsidePatrolRadius)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 256.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.patrolRadiusCells = 1.0;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Idle, actors[0].state);
}

TEST(ActorSystemTests, ActorReturnsHomeWhenOutsidePatrolRadius)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 32.0, 32.0 });

    auto sprite = makeActorSprite();
    sprite.x = 224.0;
    sprite.y = 96.0;

    SpriteCollection sprites;
    sprites.add(sprite);

    auto actor = makeChasingActor();
    actor.homeX = 96.0;
    actor.homeY = 96.0;
    actor.hasHomePosition = true;
    actor.patrolRadiusCells = 1.0;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Returning, actors[0].state);
    EXPECT_EQ("walk", sprites.all()[0].activeAnimation);
}

TEST(ActorSystemTests, PatrollingActorMovesWhenPlayerIsOutsideActionRadius)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 300.0, 220.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.patrolRadiusCells = 2.0;
    actor.patrolCircuit = true;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Patrolling, actors[0].state);
    EXPECT_EQ(0, actors[0].patrolDirection);
}

TEST(ActorSystemTests, PatrollingActorTurnsBeforeSolidWall)
{
    auto map = makeBlockedMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 300.0, 220.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.patrolRadiusCells = 2.0;
    actor.patrolCircuit = true;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Patrolling, actors[0].state);
    EXPECT_EQ(1, actors[0].patrolDirection);
}

TEST(ActorSystemTests, PatrollingActorTreatsTransparentWallAsBoundary)
{
    auto map = makeTransparentBlockedMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 300.0, 220.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.patrolRadiusCells = 2.0;
    actor.patrolCircuit = true;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 1.0);

    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(160.0, sprites.all()[0].y);
    EXPECT_EQ(ActorState::Patrolling, actors[0].state);
}

TEST(ActorSystemTests, DeadActorPlaysDeathAnimationAndDoesNotChase)
{
    auto map = makeOpenMap();
    Player player(0, 0, 60, 60, 40);
    player.setPos({ 224.0, 96.0 });

    SpriteCollection sprites;
    sprites.add(makeActorSprite());

    auto actor = makeChasingActor();
    actor.maxHealth = 50.0;
    actor.health = 0.0;
    std::vector<SpriteActor> actors = { actor };

    ActorSystem actorSystem;
    actorSystem.update(player, sprites, map, actors, 0.1);

    EXPECT_TRUE(actors[0].dead);
    EXPECT_TRUE(actors[0].deathAnimationStarted);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].x);
    EXPECT_DOUBLE_EQ(96.0, sprites.all()[0].y);
    EXPECT_EQ("death", sprites.all()[0].activeAnimation);
}
