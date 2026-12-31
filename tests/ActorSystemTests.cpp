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

#ifdef NURCADE_STORY_DIR
TEST(ActorSystemTests, AnnexGuardsUseArginesOwnFootstepsAndRifle)
{
    const auto world = std::filesystem::path(NURCADE_STORY_DIR) / "annex.world.json";
    for (const auto* layer : { "level_labs", "level_security", "level_core" }) {
        SCOPED_TRACE(layer);
        const auto result = SceneLoader{}.loadFromFile(world.string(), layer);
        ASSERT_TRUE(result.success);
        const auto& instances = result.scene.spriteInstances;
        EXPECT_EQ(1, std::count_if(instances.begin(), instances.end(), [](const auto& actor) {
            return actor.spriteSet == "argine07" && actor.rangedAttack && !actor.passThroughWalls;
        }));
    }

    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromFile(world.string(), map, "level_labs").success);
    const auto guard = map.spriteModel("argine07");
    ASSERT_TRUE(guard && guard->mesh && guard->rig);
    ASSERT_EQ(2u, guard->walkSounds.size());
    ASSERT_EQ(1u, guard->sounds.at("attack").size());
    const auto checkCue = [&](const auto& cue, const std::string& file) {
        EXPECT_EQ("effects/enemies/argine07/" + file, cue.file);
        EXPECT_TRUE(std::filesystem::is_regular_file(world.parent_path() / cue.file));
    };
    checkCue(guard->walkSounds[0], "step-1.wav");
    checkCue(guard->walkSounds[1], "step-2.wav");
    checkCue(guard->sounds.at("attack").front(), "rifle.wav");
}

TEST(ActorSystemTests, TheTrainLinksEveryBuildingOfTheStory)
{
    const std::filesystem::path directory = NURCADE_STORY_DIR;
    const std::string opening = "school.world.json"; // Without trains and lifts, see the next test.
    const std::string first = "office.world.json";
    std::vector<std::string> buildings;
    for (auto file = first; !file.empty() && buildings.size() < 7;) {
        SCOPED_TRACE(file);
        buildings.push_back(file);
        std::ifstream stream(directory / file);
        const auto world = nlohmann::json::parse(stream);

        std::map<std::string, std::string> locks; // The key that the lift asks for, by level.
        std::map<std::string, WorldMap::Point2d> arrivals;
        for (const auto& link : world.at("layerTransitions")) {
            const auto to = link.at("toLayer").get<std::string>();
            if (link.contains("targetPlayerStart")) {
                locks[to] = link.value("requiredKey", "");
                const auto& start = link.at("targetPlayerStart");
                arrivals[to] = { start.at("xCell").get<double>(), start.at("yCell").get<double>() };
            }
        }

        struct Target {
            std::string layer;
            WorldMap::Point2d place;
            std::string key; // Empty for an alien node or a captive.
        };
        std::vector<Target> targets;
        std::map<std::string, WorldMap> maps;
        for (const auto& layer : world.at("layers")) {
            const auto id = layer.at("id").get<std::string>();
            EXPECT_TRUE(WorldJsonLoader{}.loadFromDocument(world, maps[id], id).success) << id;
            for (const auto& sprite : layer.at("spriteInstances")) {
                const auto set = sprite.at("spriteSet").get<std::string>();
                const bool key = set.starts_with("item_key_");
                if (key || set == "alien_node" || sprite.at("name") == "mission_captive") {
                    targets.push_back({ id, { sprite.at("xCell").get<double>(), sprite.at("yCell").get<double>() },
                        key ? set.substr(9) : "" });
                }
            }
        }
        EXPECT_TRUE(std::any_of(targets.begin(), targets.end(), [](const auto& target) { return target.key.empty(); }));

        // Every key and every node can be reached with the keys found so far.
        std::vector<std::string> keys;
        for (bool progress = true; progress;) {
            progress = false;
            for (auto target = targets.begin(); target != targets.end();) {
                auto& map = maps[target->layer];
                map.setDoorKeyring({ keys.begin(), keys.end() });
                const auto& lock = locks[target->layer];
                const auto cell = static_cast<double>(map.getCellDx());
                const auto at = [cell](WorldMap::Point2d point) {
                    return WorldMap::Point2d{ point.first * cell, point.second * cell };
                };
                if ((lock.empty() || std::find(keys.begin(), keys.end(), lock) != keys.end())
                    && !guideRoute(map, at(arrivals.at(target->layer)), at(target->place)).empty()) {
                    if (!target->key.empty()) {
                        keys.push_back(target->key);
                    }
                    target = targets.erase(target);
                    progress = true;
                }
                else {
                    ++target;
                }
            }
        }
        for (const auto& target : targets) {
            ADD_FAILURE() << "Out of reach: " << target.layer << " " << target.key;
        }

        const auto& mission = world.at("mission");
        EXPECT_EQ(opening, mission.value("firstWorld", ""));
        EXPECT_EQ(file == first, world.contains("landingIntroModel"));
        file = mission.value("nextWorld", "");
        // The train leaves from the terminal, the dropship from the last rooftop.
        EXPECT_EQ(file.empty() ? "level_roof" : "level_station", world.at("gameGoal").at("layer"));
    }
    EXPECT_EQ((std::vector<std::string>{ "office.world.json", "annex.world.json",
        "research.world.json", "archives.world.json", "prison.world.json" }), buildings);
}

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

TEST(ActorSystemTests, TheHospitalOpensFloorByFloor)
{
    std::ifstream stream(std::filesystem::path(NURCADE_STORY_DIR) / "hospital.world.json");
    const auto world = nlohmann::json::parse(stream);
    EXPECT_EQ(world.at("startLayer"), "level_morgue");
    EXPECT_EQ(world.at("mission").at("nextWorld"), "hangar.world.json");
    EXPECT_EQ(world.at("mission").at("firstWorld"), "school.world.json");
    expectTidyLevels(world);

    for (const auto& layer : world.at("layers")) {
        for (const auto& patient : layer.at("spriteInstances")) {
            if (patient.at("spriteSet") != "patient_sitting") {
                continue;
            }
            const auto& models = layer.at("models");
            EXPECT_TRUE(std::any_of(models.begin(), models.end(), [&](const nlohmann::json& model) {
                return model.at("asset") == "Waiting chairs"
                    && std::abs(model.at("xCell").get<double>() - patient.at("xCell").get<double>()) < 0.2
                    && std::abs(model.at("yCell").get<double>() - patient.at("yCell").get<double>()) < 0.1;
            })) << patient.at("name") << " sits on nothing.";
        }
    }

    // The car waits behind the gate of the last key.
    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromDocument(world, map, "level_emergency").success);
    const double cell = map.getCellDx();
    const WorldMap::Point2d lift{ 2.5 * cell, 13.5 * cell }, car{ 2.5 * cell, 3.5 * cell };
    map.setDoorKeyring({ "green", "red" });
    EXPECT_TRUE(guideRoute(map, lift, car).empty());
    map.setDoorKeyring({ "blue" });
    EXPECT_FALSE(guideRoute(map, lift, car).empty());
}

// The school has an extinguisher with the same name, in other units.
TEST(ActorSystemTests, TheExtinguishersAreAsTallAsRealOnes)
{
    for (const auto* file : { "office.world.json", "school.world.json" }) {
        std::ifstream stream(std::filesystem::path(NURCADE_STORY_DIR) / file);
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

TEST(ActorSystemTests, ACarTakesThePlayerToTheHangar)
{
    std::ifstream stream(std::filesystem::path(NURCADE_STORY_DIR) / "hangar.world.json");
    const auto world = nlohmann::json::parse(stream);
    EXPECT_EQ(world.at("mission").at("nextWorld"), "office.world.json");
    expectTidyLevels(world);

    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromDocument(world, map, "level_airfield").success);
    const double cell = map.getCellDx();
    const auto intro = LandingIntro::create(world, map, Player{});
    ASSERT_TRUE(intro);
    EXPECT_TRUE(intro->drives());
    EXPECT_TRUE(world.at("landingIntroApproach").contains("steeringWheel"));
    EXPECT_FALSE(world.at("modelAssets").at("Fire in a drum").at("flames").empty());

    // The only way on board leads through the open front of the hangar.
    const WorldMap::Point2d gate{ 3.4 * cell, 18.2 * cell }, ramp{ 20.3 * cell, 8.5 * cell };
    EXPECT_FALSE(guideRoute(map, gate, ramp).empty());
    EXPECT_TRUE(map.blocksMovement({ 17 * cell, 15 * cell }, { 17 * cell, 13 * cell }, 0.2 * cell));
}

TEST(ActorSystemTests, TheSchoolIsCrossedThroughCorridorsWithoutAWayBack)
{
    std::ifstream stream(std::filesystem::path(NURCADE_STORY_DIR) / "school.world.json");
    const auto world = nlohmann::json::parse(stream);
    EXPECT_EQ(world.at("mission").at("nextWorld"), "hospital.world.json");
    EXPECT_FALSE(world.at("mission").contains("firstWorld"));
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

TEST(ActorSystemTests, ThePilotSitsInTheCockpitOfTheDropship)
{
    for (const auto* file : { "office.world.json", "prison.world.json" }) {
        SCOPED_TRACE(file);
        const auto world = std::filesystem::path(NURCADE_STORY_DIR) / file;
        WorldMap map;
        ASSERT_TRUE(WorldJsonLoader{}.loadFromFile(world.string(), map, "level_roof").success);
        const auto pilot = map.spriteModel("cyborg_pilot");
        ASSERT_TRUE(pilot && pilot->mesh && pilot->rig);
        EXPECT_TRUE(pilot->rig->clips.at("idle").loop);
        const auto& models = map.getModels();
        const auto find = [&](const char* name) {
            return std::find_if(models.begin(), models.end(), [&](const auto& model) { return model.mesh->assetName == name; });
        };
        const auto ship = find("Tevy dropship");
        const auto cockpit = find("Dropship cockpit");
        ASSERT_TRUE(ship != models.end() && cockpit != models.end());
        EXPECT_DOUBLE_EQ(ship->x, cockpit->x);
        EXPECT_DOUBLE_EQ(ship->height, cockpit->height);

        const auto loaded = SceneLoader{}.loadFromFile(world.string(), "level_roof");
        const auto& sprites = loaded.scene.spriteInstances;
        const auto seat = std::find_if(sprites.begin(), sprites.end(),
            [](const auto& sprite) { return sprite.spriteSet == "cyborg_pilot"; });
        ASSERT_NE(sprites.end(), seat);
        EXPECT_FALSE(seat->chasePlayer);
        const double cell = map.getCellDx();
        EXPECT_NEAR(map.groundHeightAt(seat->xCell * cell, seat->yCell * cell), seat->verticalOffsetCells * cell, 0.05 * cell);
        // The player can stand behind the seats, not on them.
        EXPECT_FALSE(map.blocksMovement({ 9.6 * cell, 7.25 * cell }, { 6.95 * cell, 7.25 * cell }, cell / 8.0));
        EXPECT_TRUE(map.blocksMovement({ 6.95 * cell, 7.25 * cell }, { 6.5 * cell, 7.25 * cell }, cell / 8.0));
    }
}

TEST(ActorSystemTests, TheCaptiveWaitsBehindThreeGatesInARow)
{
    const std::string file = NURCADE_STORY_DIR "/prison.world.json";
    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromFile(file, map, "level_isolation").success);
    const auto loaded = SceneLoader{}.loadFromFile(file, "level_isolation");
    const auto& sprites = loaded.scene.spriteInstances;
    const auto captive = std::find_if(sprites.begin(), sprites.end(),
        [](const auto& sprite) { return sprite.name == "mission_captive"; });
    ASSERT_NE(sprites.end(), captive);
    EXPECT_FALSE(captive->chasePlayer);
    const double cell = map.getCellDx();
    const WorldMap::Point2d lift{ 2.5 * cell, 14.5 * cell }, cage{ captive->xCell * cell, captive->yCell * cell };
    const auto open = [&](std::set<std::string> keys) {
        map.setDoorKeyring({ keys.begin(), keys.end() });
        return !guideRoute(map, lift, cage).empty();
    };
    EXPECT_FALSE(open({}));
    EXPECT_FALSE(open({ "red", "blue" }));
    EXPECT_FALSE(open({ "green", "blue" }));
    EXPECT_FALSE(open({ "green", "red" }));
    EXPECT_TRUE(open({ "green", "red", "blue" }));

    // The view passes between the bars, the shots do not.
    const WorldMap::Point2d outside{ 11.5 * cell, 6.5 * cell }, inside{ 13.5 * cell, 6.5 * cell };
    EXPECT_FALSE(map.blocksLineOfSight(outside, inside));
    EXPECT_TRUE(map.blocksAttack(outside, inside));

    const auto elena = map.spriteModel(captive->spriteSet);
    ASSERT_TRUE(elena && elena->mesh && elena->rig);
    EXPECT_TRUE(elena->rig->clips.contains("idle"));
    EXPECT_TRUE(elena->rig->clips.contains("walk"));
}

TEST(ActorSystemTests, AliensComeOnlyThroughThePassagesOfTheNodes)
{
    for (const auto* building : { "office", "annex", "research", "archives", "prison", "school", "hospital", "hangar" }) {
        const auto file = std::string(NURCADE_STORY_DIR) + "/" + building + ".world.json";
        std::ifstream stream(file);
        const auto world = nlohmann::json::parse(stream);
        const bool first = building == std::string("office");
        const bool human = first || building == std::string("prison")
            || building == std::string("school") || building == std::string("hospital")
            || building == std::string("hangar"); // The aliens do not come here.
        const bool infected = building == std::string("hospital");
        int soldiers = 0, androids = 0, zombies = 0;
        for (const auto& layer : world.at("layers")) {
            const auto id = layer.at("id").get<std::string>();
            SCOPED_TRACE(file + " " + id);
            WorldMap map;
            ASSERT_TRUE(WorldJsonLoader{}.loadFromDocument(world, map, id).success);
            const double cell = map.getCellDx();
            std::map<std::string, WorldMap::Point2d> nodes;
            std::map<std::string, int> passages, arrivals;
            std::vector<SceneLoader::SpriteInstance> sprites;
            for (const auto& entry : layer.at("spriteInstances")) {
                auto& sprite = sprites.emplace_back();
                sprite.name = entry.value("name", "");
                sprite.spriteSet = entry.at("spriteSet").get<std::string>();
                sprite.portal = entry.value("portal", "");
                sprite.xCell = entry.at("xCell").get<double>();
                sprite.yCell = entry.at("yCell").get<double>();
            }
            const auto placeOf = [cell](const auto& sprite) {
                return WorldMap::Point2d{ sprite.xCell * cell, sprite.yCell * cell };
            };
            for (const auto& sprite : sprites) {
                if (sprite.spriteSet == "alien_node") {
                    nodes[sprite.name] = placeOf(sprite);
                }
            }
            for (const auto& sprite : sprites) {
                const bool alien = sprite.spriteSet == "sheet_brute" || sprite.spriteSet == "missile_brute";
                const bool passage = sprite.spriteSet == "time_rift";
                EXPECT_EQ(alien || passage, !sprite.portal.empty()) << sprite.name;
                soldiers += sprite.spriteSet == "rifleman" || sprite.spriteSet == "argine07";
                androids += sprite.spriteSet == "cyborg_guard" || sprite.spriteSet == "hover_sentinel";
                if (human) {
                    EXPECT_FALSE(alien || passage) << sprite.name;
                    zombies += sprite.spriteSet == "soldier";
                }
                if (sprite.portal.empty()) {
                    continue;
                }
                ASSERT_TRUE(nodes.contains(sprite.portal));
                ++(alien ? arrivals : passages)[sprite.portal];
                const auto place = placeOf(sprite);
                const auto node = nodes[sprite.portal];
                EXPECT_FALSE(map.blocksMovement(place, place, 0.25 * cell));
                EXPECT_FALSE(map.blocksAttack(node, place));
                EXPECT_LT(std::hypot(node.first - place.first, node.second - place.second), 1.3 * cell);
            }
            for (const auto& [name, place] : nodes) {
                EXPECT_EQ(human ? 0 : 1, passages[name]) << name;
                EXPECT_EQ(human, arrivals[name] == 0) << name;
            }
        }
        if (human) {
            EXPECT_EQ(infected, zombies >= 10); // The first of them are in the hospital.
            if (first || building == std::string("prison") || building == std::string("school")) {
                EXPECT_GE(soldiers, 10);
                EXPECT_GE(androids, building == std::string("school") ? 3 : 4);
            }
        }
    }
}

TEST(ActorSystemTests, StationAddsOneSingleShotArgineAlongsideTheCyborg)
{
    const auto result = SceneLoader{}.loadFromFile(NURCADE_STORY_DIR "/research.world.json", "level_station");
    ASSERT_TRUE(result.success);
    int guards = 0;
    int argines = 0;
    for (const auto& instance : result.scene.spriteInstances) {
        if (instance.spriteSet == "cyborg_guard") {
            ++guards;
        }
        if (instance.spriteSet != "argine07") {
            continue;
        }
        ++argines;
        EXPECT_DOUBLE_EQ(3.5, instance.xCell);
        EXPECT_DOUBLE_EQ(6.5, instance.yCell);
        EXPECT_TRUE(instance.chasePlayer && instance.rangedAttack);
        EXPECT_FALSE(instance.passThroughWalls || instance.patrolCircuit);
        EXPECT_DOUBLE_EQ(0.18, instance.collisionRadiusCells);
        EXPECT_EQ(1, instance.attackBurstShots);
        EXPECT_DOUBLE_EQ(1.6, instance.attackBurstPauseSeconds);
    }
    EXPECT_EQ(1, guards);
    EXPECT_EQ(1, argines);
}

TEST(ActorSystemTests, ArmoryPartitionsBlockBothSidesAndLeaveTheirRecessesOpen)
{
    WorldMap map;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromFile(NURCADE_STORY_DIR "/research.world.json", map, "level_1").success);
    const auto cell = map.getCellDx();
    const auto at = [cell](double x, double z) { return WorldMap::Point2d{x * cell, z * cell}; };
    const auto barrier = [&](auto a, auto b) {
        for (int side : {0, 1}) {
            SCOPED_TRACE(side);
            EXPECT_TRUE(map.blocksMovement(a, b, cell / 8.0));
            EXPECT_TRUE(map.blocksMovement(a, b, cell * 0.2));
            EXPECT_TRUE(map.blocksLineOfSight(a, b));
            EXPECT_TRUE(map.blocksAttack(a, b));
            EXPECT_DOUBLE_EQ(0, map.actorSoundGain(a, b));
            std::swap(a, b);
        }
    };
    barrier(at(12.5, 2.2), at(12.5, 2.8)); // I
    barrier(at(9.2, 6.2), at(9.8, 6.8));   // L corner
    barrier(at(11.25, 2.8), at(11.75, 2.8)); // T stem
    barrier(at(11.1, 2.2), at(11.1, 2.8));   // T west arm
    barrier(at(12, 2.2), at(12, 2.8));       // T to I seam
    EXPECT_FALSE(map.blocksMovement(at(11.2, 2.2), at(14.7, 2.2), cell * 0.2));
    EXPECT_FALSE(map.blocksMovement(at(9.2, 6.2), at(9.2, 6.8), cell / 8.0));
    EXPECT_FALSE(map.blocksMovement(at(11.2, 2.8), at(11.2, 4.9), cell / 8.0));

    const auto locked = [&]() {
        return map.blocksMovement(at(6.8, 11.5), at(8.2, 11.5), cell / 8.0,
            WorldMap::DoorPolicy::PlanRoute);
    };
    EXPECT_TRUE(locked());
    map.setDoorKeyring({"green"});
    EXPECT_FALSE(locked());
}

TEST(ActorSystemTests, CompanionCanLeadFromTheShuttleToEachKeyAndTheVault)
{
    using Stop = std::pair<const char*, const char*>;
    for (const auto& [building, layer] : { Stop{ "office", "level_roof" }, Stop{ "research", "level_1" },
             Stop{ "research", "level_0" }, Stop{ "archives", "level_5" }, Stop{ "archives", "level_4" },
             Stop{ "archives", "level_2" }, Stop{ "archives", "level_final" },
             Stop{ "prison", "level_cells" }, Stop{ "prison", "level_guards" }, Stop{ "prison", "level_yard" },
             Stop{ "prison", "level_isolation" }, Stop{ "hospital", "level_morgue" },
             Stop{ "hospital", "level_emergency" }, Stop{ "hospital", "level_isolation_ward" },
             Stop{ "hospital", "level_surgery" } }) {
        SCOPED_TRACE(layer);
        const auto file = std::string(NURCADE_STORY_DIR) + "/" + building + ".world.json";
        WorldMap map;
        const auto world = WorldJsonLoader{}.loadFromFile(file, map, layer);
        ASSERT_TRUE(world.success);
        const auto loaded = SceneLoader{}.loadFromFile(file, layer);
        ASSERT_TRUE(loaded.success);
        const auto cell = map.getCellDx();
        WorldMap::Point2d lift{ 2.5 * cell, 14.5 * cell }, goal{14.5 * cell, 3.5 * cell};
        if (world.activeLayerId == "level_roof") {
            lift = {3.5 * cell, 12.5 * cell};
            goal = {10.73 * cell, 7.25 * cell}; // On board the dropship.
        }
        if (world.activeLayerId == "level_0" || world.activeLayerId == "level_4"
            || world.activeLayerId == "level_guards" || world.activeLayerId == "level_isolation_ward") map.setDoorKeyring({"green"});
        if (world.activeLayerId == "level_2" || world.activeLayerId == "level_yard"
            || world.activeLayerId == "level_surgery") map.setDoorKeyring({"green", "red"});
        if (world.activeLayerId == "level_final" || world.activeLayerId == "level_isolation") map.setDoorKeyring({"green", "red", "blue"});
        int guides = 0, guards = 0;
        for (const auto& item : loaded.scene.spriteInstances) {
            if (item.name == "mission_guide") {
                ++guides;
                EXPECT_NEAR(0.16, item.scaleCells, 1e-6);
                EXPECT_NEAR(0.07, item.collisionRadiusCells, 1e-6);
                EXPECT_FALSE(item.chasePlayer);
                EXPECT_EQ(0, item.attackDamage);
                if (world.activeLayerId == "level_roof") {
                    const WorldMap::Point2d seat{item.xCell * cell, item.yCell * cell};
                    const double radius = item.collisionRadiusCells * cell;
                    EXPECT_GT(radius, 0);
                    EXPECT_GT(std::abs(seat.second - 7.25 * cell), radius + cell / 8.0);
                    EXPECT_FALSE(map.blocksMovement(seat, {11.3 * cell, seat.second}, radius));
                }
            }
            if (item.name.starts_with("roof_guard_")) {
                ++guards;
                EXPECT_FALSE(map.blocksMovement({item.xCell * cell, item.yCell * cell},
                    {item.xCell * cell, item.yCell * cell}, item.collisionRadiusCells * cell));
            }
            EXPECT_FALSE(world.activeLayerId == "level_roof" && item.spriteSet.starts_with("item_weapon_"));
            if (item.spriteSet.starts_with("item_key_") || item.name == "mission_captive") {
                goal = {item.xCell * cell, item.yCell * cell};
            }
        }
        EXPECT_EQ(1, guides);
        if (world.activeLayerId == "level_roof") {
            EXPECT_EQ(2, guards);
            EXPECT_GT(map.groundHeightAt(goal.first, goal.second), 0);
            EXPECT_FALSE(map.blocksMovement({9.68 * cell, 7.25 * cell}, goal, cell / 8.0));
        }
        EXPECT_FALSE(guideRoute(map, lift, goal).empty());
        EXPECT_FALSE(guideRoute(map, goal, lift).empty());
        const GuideLift entrance{lift, {0, -1}, static_cast<double>(cell)};
        const auto radius = cell * 0.07;
        // The library and the archives have a wall to the right of the entrance.
        const auto vault = world.activeLayerId == "level_final";
        const auto waiting = entrance.outside(vault ? 1.0 : 1.45, world.activeLayerId == "level_2" || world.activeLayerId == "level_5" ? -0.85 : 0.85);
        EXPECT_FALSE(entrance.blocks(waiting, waiting, radius));
        EXPECT_FALSE(guideRoute(map, waiting, goal, radius, &entrance).empty());
        EXPECT_FALSE(guideRoute(map, goal, waiting, radius, &entrance).empty());
        const auto approach = entrance.outside(vault ? 1.0 : 2.0, 0);
        if (vault) {
            EXPECT_FALSE(map.blocksMovement(entrance.outside(1.0, 1.0), approach, cell / 8.0));
        }
        EXPECT_FALSE(map.blocksMovement(approach, lift, cell / 8.0, WorldMap::DoorPolicy::PlanRoute));
        for (const auto& item : loaded.scene.spriteInstances) {
            if (!item.explosive) continue;
            const WorldMap::Point2d center{item.xCell * cell, item.yCell * cell};
            EXPECT_FALSE(entrance.blocks(center, center, item.scaleCells * cell * 0.28)) << item.name;
        }
    }
}
#endif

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
