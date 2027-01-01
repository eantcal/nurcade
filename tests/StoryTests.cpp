// The arrival, the steps, the guide and the mission summary.
#include "Arsenal.h"
#include "Combat.h"
#include "Footsteps.h"
#include "Guide.h"
#include "LandingIntro.h"
#include "Lifts.h"
#include "Mission.h"
#include "MissionSummary.h"
#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldJsonLoader.h"
#include "WorldMap.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;
constexpr double kStep = 0.05;

struct Hall {
    Hall()
    {
        const std::vector<Cell> cells(12 * 12, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 12, 12));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
        player.setPos({ 2.5 * kCell, 6.5 * kCell });
        player.faceDegrees(0.0);
    }

    void addModel(const std::string& name)
    {
        auto mesh = std::make_shared<WorldModelMesh>();
        mesh->assetName = name;
        auto models = map.getModels();
        models.push_back({ .mesh = mesh, .x = 6 * kCell, .y = 6 * kCell, .yawDegrees = 0, .height = kCell });
        map.setModels(std::move(models));
    }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
};

struct LandingIntroTests : ::testing::Test, Hall {
    // Returns the duration in seconds.
    double fly(LandingIntro& intro)
    {
        int steps = 1;
        while (steps < 1000 && intro.advance(kStep, [this](const char* file, int, std::stop_token) {
            sounds.push_back(file);
        })) {
            ++steps;
        }
        return steps * kStep;
    }

    std::vector<std::string> sounds;
};

struct FootstepsTests : ::testing::Test, Hall {
    FootstepsTests()
    {
        nu::rcade::BlockDefinition block;
        block.floor.footstepMaterial = nu::rcade::FootstepMaterial::Wood;
        map.setBlockDefinition(1, block);
        for (int row = 0; row < map.getRowCount(); ++row) {
            for (int column = 0; column < map.getColCount(); ++column) {
                map.setBlockId(row, column, 1);
            }
        }
    }

    int walk(double cells, bool running)
    {
        int steps = 0;
        for (double x = 0.0; x < cells - 1e-9; x += 0.05) {
            steps += footsteps.advance(map, { x * kCell, kCell }, { (x + 0.05) * kCell, kCell }, running).has_value();
        }
        return steps;
    }

    Footsteps footsteps;
};

struct MissionSummaryTests : ::testing::Test {
    MissionSummaryTests() { std::filesystem::remove(file); }
    ~MissionSummaryTests() override { std::filesystem::remove(file); }

    void finish(double seconds)
    {
        GameCompletionStats stats;
        stats.killedEnemies = 2;
        stats.acquiredItems = 3;
        stats.destroyedProps = 1;
        summary.begin(stats, seconds, file);
        for (int step = 0; step < 1000 && !summary.enteringName() && !summary.awaitingRestart(); ++step) {
            ticks += summary.advance(kStep);
        }
    }

    const std::string file = (std::filesystem::temp_directory_path() / "nurcade_story_test.json").string();
    MissionSummary summary;
    int ticks = 0;
};

struct GuideTests : ::testing::Test, Hall {
    GuideTests()
    {
        mission.load("world", nlohmann::json::parse(
            R"({ "gameGoal": { "layer": "hall", "row": 6, "column": 10 }, "layers": [ { "id": "hall" } ] })"));
        Sprite robot;
        robot.x = 4.5 * kCell;
        robot.y = 6.5 * kCell;
        robot.scale = 20.0;
        Guide::prepare(robot, nullptr, kCell);
        guide.enterLevel(sprites.add(robot));
    }

    GuideScene scene()
    {
        return { player, map, sprites, combat, life, kit, arsenal, mission, lifts, layer };
    }

    void run(double seconds)
    {
        for (double time = 0.0; time < seconds; time += kStep) {
            guide.update(scene(), kStep);
            guide.updateProjection(scene(), kStep);
        }
    }

    SpriteCollection sprites;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
    PlayerKit kit;
    Arsenal arsenal;
    Mission mission;
    Lifts lifts;
    std::string layer = "hall";
    std::vector<std::string> messages;
    Guide guide{ [this](const std::string& message) { messages.push_back(message); } };
};

} // namespace

TEST_F(LandingIntroTests, AWorldWithoutTheModelHasNoArrival)
{
    EXPECT_FALSE(LandingIntro::create(nlohmann::json::object(), map, player));
    EXPECT_FALSE(LandingIntro::create({ { "landingIntroModel", "shuttle" } }, map, player));
}

TEST_F(LandingIntroTests, TheModelDescendsToItsPlace)
{
    addModel("shuttle");
    auto intro = LandingIntro::create({ { "landingIntroModel", "shuttle" } }, map, player);
    ASSERT_TRUE(intro);
    EXPECT_FALSE(intro->hasRamp());
    ASSERT_EQ(intro->pose(map).size(), 1u);
    EXPECT_FLOAT_EQ(intro->pose(map)[0].transform[13], 2.0f * static_cast<float>(kCell));
    EXPECT_NEAR(fly(*intro), 6.5, 2 * kStep);
    EXPECT_TRUE(intro->pose(map).empty());
    EXPECT_TRUE(sounds.empty()); // Only the dropship has an engine.
}

TEST_F(LandingIntroTests, TheDropshipOpensItsRamp)
{
    addModel(std::string(kDropshipAsset));
    addModel("ramp");
    auto intro = LandingIntro::create(nlohmann::json::parse(R"({
        "landingIntroModel": "Tevy dropship",
        "landingIntroRamp": { "asset": "ramp",
            "hinge": { "heightFraction": 0.2, "forwardFraction": 0.5, "closedDegrees": 90 },
            "camera": { "xCell": 8, "yCell": 9, "facingDegrees": 270 } } })"), map, player);
    ASSERT_TRUE(intro);
    EXPECT_TRUE(intro->hasRamp());
    EXPECT_DOUBLE_EQ(intro->camera().getX(), 8 * kCell);
    EXPECT_DOUBLE_EQ(intro->camera().getY(), 9 * kCell);
    EXPECT_EQ(intro->pose(map).size(), 2u);
    EXPECT_NEAR(fly(*intro), 7.55, 2 * kStep);
    EXPECT_TRUE(intro->pose(map).empty()); // Both models are where the level has them.
    EXPECT_EQ(sounds.size(), 3u);
}

TEST_F(LandingIntroTests, TheCabinComesDownWithTheShip)
{
    addModel(std::string(kDropshipAsset));
    addModel("cabin");
    addModel("lamp");
    WorldModelWalkway walkway;
    walkway.floors.push_back({ -1, 1, 0.5, 0.5, 0.3, 0.3 });
    auto models = map.getModels();
    auto ship = std::make_shared<WorldModelMesh>(*models[0].mesh);
    ship->walkway = walkway;
    ship->vertices.resize(3);
    ship->indices = { 0, 1, 2 };
    models[0].mesh = ship;
    models[0].collision = true;
    map.setModels(std::move(models));
    ASSERT_GT(map.groundHeightAt(6 * kCell, 6 * kCell), 0.0);
    SpriteCollection sprites;
    Sprite pilot;
    pilot.x = pilot.y = 6 * kCell;
    pilot.verticalOffset = 5.0;
    sprites.add(pilot);
    pilot.x = 9 * kCell;
    sprites.add(pilot);

    auto intro = LandingIntro::create(nlohmann::json::parse(R"({ "landingIntroModel": "Tevy dropship",
        "landingIntroFittings": [ "cabin", "missing" ] })"), map, player);
    ASSERT_TRUE(intro);
    const auto lift = 2.0 * kCell;
    ASSERT_EQ(intro->pose(map).size(), 2u);
    EXPECT_EQ(intro->pose(map)[1].modelIndex, 1u);
    EXPECT_FLOAT_EQ(intro->pose(map)[1].transform[13], static_cast<float>(lift));
    intro->carry(sprites, map);
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, 5.0 + lift);
    EXPECT_DOUBLE_EQ(sprites.get(1)->verticalOffset, 5.0); // Outside.
    fly(*intro);
    intro->carry(sprites, map);
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, 5.0);

    auto skipped = LandingIntro::create({ { "landingIntroModel", "Tevy dropship" } }, map, player);
    skipped->carry(sprites, map);
    skipped->setDown(sprites);
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, 5.0);
}

TEST_F(LandingIntroTests, TheFlightIsSeenFromTheCabin)
{
    addModel(std::string(kDropshipAsset));
    addModel("ramp");
    auto models = map.getModels();
    auto ship = std::make_shared<WorldModelMesh>(*models[0].mesh);
    WorldModelWalkway walkway;
    walkway.floors.push_back({ -1, 1, 0.5, 0.5, 0.3, 0.3 });
    ship->walkway = walkway;
    ship->vertices.resize(3);
    ship->indices = { 0, 1, 2 };
    models[0].mesh = ship;
    models[0].collision = true;
    map.setModels(std::move(models));
    SpriteCollection sprites;
    Sprite pilot;
    pilot.x = pilot.y = 6 * kCell;
    pilot.verticalOffset = 5.0;
    pilot.facingRadians = 1.0;
    sprites.add(pilot);

    auto config = nlohmann::json::parse(R"({ "landingIntroModel": "Tevy dropship",
        "landingIntroRamp": { "asset": "ramp",
            "hinge": { "heightFraction": 0.2, "forwardFraction": 0.5, "closedDegrees": 90 },
            "camera": { "xCell": 8, "yCell": 9, "facingDegrees": 270 } },
        "landingIntroApproach": { "seconds": 4, "pitchDegrees": 0, "lookDown": 0.25,
            "eyeStart": { "forwardCells": 0.5, "heightCells": 0.5, "rightCells": 0 },
            "eyeEnd": { "forwardCells": 0.5, "heightCells": 0.5, "rightCells": 0 },
            "path": [ { "xCell": 40, "heightCells": 9, "yCell": 6 }, { "xCell": 30, "heightCells": 7, "yCell": 6 },
                { "xCell": 20, "heightCells": 5, "yCell": 6 }, { "xCell": 10, "heightCells": 3, "yCell": 6 } ],
            "lines": [ { "start": 1, "end": 2, "speaker": "Pilot", "text": "Almost there.", "voice": "pilot" } ] } })");
    auto intro = LandingIntro::create(config, map, player);
    ASSERT_TRUE(intro);
    EXPECT_TRUE(intro->flying());

    // It starts far away and flies toward -X, with the eye half a cell ahead of its origin.
    const auto poses = intro->pose(map);
    ASSERT_EQ(poses.size(), 2u);
    EXPECT_NEAR(intro->camera().getX(), 39.5 * kCell, 1.0);
    EXPECT_NEAR(intro->camera().getY(), 6 * kCell, 1.0);
    EXPECT_NEAR(intro->camera().getCenterProj(), 9.5, 0.01);
    const auto& hull = poses[0].transform;
    for (std::size_t row = 0; row < 3; ++row) { // Rigid: no scaling.
        EXPECT_NEAR(std::hypot(hull[row], hull[4 + row], hull[8 + row]), 1.0, 1e-4);
    }
    const auto x = hull[0] * 6 * kCell + hull[8] * 6 * kCell + hull[12];
    const auto z = hull[2] * 6 * kCell + hull[10] * 6 * kCell + hull[14];
    EXPECT_NEAR(x, 40 * kCell, 0.1);
    EXPECT_NEAR(z, 6 * kCell, 0.1);

    // The instruments follow the flight: 30 cells of 3 metres in 4 seconds, 6 cells down, toward the west.
    InstrumentReadings readings;
    intro->measure(readings);
    EXPECT_NEAR(readings[InstrumentReadings::Heading], 270.0, 0.5);
    EXPECT_NEAR(readings[InstrumentReadings::Progress], 0.0, 0.01);
    EXPECT_GT(readings[InstrumentReadings::Altitude], 6 * 3.0);
    EXPECT_GT(readings[InstrumentReadings::Speed], 1.0);
    EXPECT_LT(readings[InstrumentReadings::Climb], 0.0);
    EXPECT_DOUBLE_EQ(readings[InstrumentReadings::Ramp], 0.0);

    // The pilot travels in the cabin, then is back where the level has them.
    intro->carry(sprites, map);
    EXPECT_NEAR(sprites.get(0)->x, 40 * kCell, 0.1);
    EXPECT_GT(sprites.get(0)->verticalOffset, 9 * kCell);

    EXPECT_FALSE(intro->line());
    int started = 0;
    double spoken = 0.0;
    double nearest = 40 * kCell;
    for (double time = 0.0; time < 3.5; time += kStep) {
        intro->advance(kStep, [this](const char* file, int, std::stop_token) { sounds.push_back(file); });
        intro->pose(map);
        EXPECT_LE(intro->camera().getX(), nearest); // Never back.
        nearest = intro->camera().getX();
        started += intro->startedLine() != nullptr;
        spoken += intro->line() ? kStep : 0.0;
    }
    EXPECT_EQ(started, 1);
    EXPECT_NEAR(spoken, 1.0, 2 * kStep);

    EXPECT_NEAR(fly(*intro), 0.5 + 7.55, 4 * kStep);
    EXPECT_FALSE(intro->flying());
    intro->measure(readings);
    EXPECT_NEAR(readings[InstrumentReadings::Altitude], 0.0, 0.01);
    EXPECT_DOUBLE_EQ(readings[InstrumentReadings::Speed], 0.0);
    EXPECT_NEAR(readings[InstrumentReadings::Ramp], 1.0, 0.01);
    EXPECT_DOUBLE_EQ(intro->camera().getX(), 8 * kCell);
    intro->pose(map);
    intro->carry(sprites, map);
    EXPECT_DOUBLE_EQ(sprites.get(0)->x, 6 * kCell);
    EXPECT_DOUBLE_EQ(sprites.get(0)->y, 6 * kCell);
    EXPECT_DOUBLE_EQ(sprites.get(0)->facingRadians, 1.0);
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, 5.0);
    EXPECT_EQ(sounds.size(), 4u);

    auto& path = config["landingIntroApproach"]["path"];
    path.erase(path.begin() + 1, path.end());
    EXPECT_FALSE(LandingIntro::create(config, map, player)->flying()); // Incomplete: only the descent.
}

TEST_F(LandingIntroTests, TheShipLeavesThePlayerAndFliesAway)
{
    addModel("transport");
    addModel("ramp");
    auto models = map.getModels();
    for (auto& model : models) {
        model.elevation = -8 * kCell; // It waits under the level.
    }
    map.setModels(std::move(models));
    SpriteCollection sprites;
    Sprite pilot;
    pilot.x = pilot.y = 6 * kCell;
    pilot.verticalOffset = -8 * kCell + 5.0;
    sprites.add(pilot);
    Sprite commander = pilot;
    commander.x = 7 * kCell;
    for (const char* name : { "idle", "walk" }) {
        commander.animations.emplace_back().name = name;
    }
    sprites.add(commander);
    auto intro = LandingIntro::create(nlohmann::json::parse(R"({ "landingIntroModel": "transport",
        "landingIntroRamp": { "asset": "ramp",
            "hinge": { "heightFraction": 0.2, "forwardFraction": 0.5, "closedDegrees": 90 },
            "camera": { "xCell": 10, "yCell": 6, "facingDegrees": 180 } },
        "landingIntroApproach": { "seconds": 1, "pitchDegrees": 0, "lookDown": 0,
            "eyeStart": { "forwardCells": 0.5, "heightCells": 0.5, "rightCells": 0 },
            "eyeEnd": { "forwardCells": 0.5, "heightCells": 0.5, "rightCells": 0 },
            "path": [ { "xCell": 20, "heightCells": 5, "yCell": 6 }, { "xCell": 10, "heightCells": 3, "yCell": 6 } ] },
        "landingIntroDeparture": { "holdSeconds": 2, "seconds": 6,
            "path": [ { "xCell": 6, "heightCells": 4, "yCell": 6 }, { "xCell": 6, "heightCells": 20, "yCell": -30 } ],
            "walker": { "sprite": { "xCell": 7, "yCell": 6 }, "startSeconds": 7, "cellsPerSecond": 1,
                "path": [ { "xCell": 7, "heightCells": 0.5, "yCell": 6 }, { "xCell": 9, "heightCells": 0, "yCell": 6 } ] },
            "lines": [ { "start": 1, "end": 2, "speaker": "Pilot", "text": "Good luck." } ] } })"), map, player);
    ASSERT_TRUE(intro);
    int started = 0;
    double nearest = 1e9;
    double highest = 0.0;
    double veil = 0.0;
    double seconds = 0.0;
    bool walked = false;
    const auto play = [this](const char* file, int, std::stop_token) { sounds.push_back(file); };
    while (seconds < 100.0 && intro->advance(kStep, play)) {
        seconds += kStep;
        started += intro->startedLine() != nullptr;
        const auto poses = intro->pose(map);
        ASSERT_EQ(poses.size(), 2u); // Under the level without a pose.
        intro->carry(sprites, map);
        const auto& hull = poses[0].transform;
        const auto height = hull[1] * 6 * kCell - hull[5] * 8 * kCell + hull[9] * 6 * kCell + hull[13];
        EXPECT_NEAR(sprites.get(0)->verticalOffset, height + 5.0, 1.0); // The pilot stays aboard.
        EXPECT_EQ(sprites.get(1)->visible, !intro->flying());
        walked = walked || (sprites.get(1)->activeAnimation == "walk" && sprites.get(1)->x > 8 * kCell && sprites.get(1)->facingRadians == 0.0);
        if (!intro->flying()) {
            nearest = std::min<double>(nearest, height);
            highest = std::max<double>(highest, height);
        }
        veil = intro->veil().opacity;
    }
    EXPECT_NEAR(seconds, 1.0 + 5.25 + 2 * 1.65 + 2.0 + 6.0, 4 * kStep);
    EXPECT_NEAR(nearest, 0.0, 0.5); // It touched the floor.
    EXPECT_GT(highest, 18 * kCell);
    EXPECT_GT(intro->camera().getSlope(), 0); // The player looks up.
    EXPECT_GT(veil, 0.9);
    EXPECT_TRUE(walked);
    EXPECT_NEAR(sprites.get(1)->x, 9 * kCell, 1e-6); // The player stays on the ground.
    EXPECT_NEAR(sprites.get(1)->verticalOffset, 0.0, 1e-6);
    EXPECT_EQ(sprites.get(1)->activeAnimation, "idle");
    EXPECT_EQ(started, 1);
    EXPECT_EQ(std::count(sounds.begin(), sounds.end(), "effects/dropship/hatch-opening.ogg"), 2);
    intro->setDown(sprites);
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, -8 * kCell + 5.0);
    EXPECT_DOUBLE_EQ(sprites.get(1)->verticalOffset, -8 * kCell + 5.0); // Under the level, out of sight.
}

TEST_F(LandingIntroTests, AMissileEndsTheFlightWithACrash)
{
    for (const char* name : { "ship", "missile", "wreck" }) {
        addModel(name);
    }
    auto models = map.getModels();
    models[0].elevation = models[1].elevation = -12 * kCell; // Out of sight, under the ground.
    map.setModels(std::move(models));

    SpriteCollection sprites;
    Sprite pilot;
    pilot.x = pilot.y = 6 * kCell;
    pilot.verticalOffset = -11.5 * kCell;
    sprites.add(pilot);
    Sprite doctor;
    doctor.x = doctor.y = 7 * kCell;
    for (const char* name : { "idle", "wounded", "death" }) {
        doctor.animations.emplace_back().name = name;
    }
    sprites.add(doctor);

    const auto config = nlohmann::json::parse(R"({ "landingIntroModel": "ship",
        "landingIntroApproach": { "seconds": 6, "pitchDegrees": 10, "lookDown": 0.2,
            "eyeStart": { "forwardCells": 0, "heightCells": 0.5, "rightCells": 0 },
            "eyeEnd": { "forwardCells": 0, "heightCells": 0.5, "rightCells": 0 },
            "crash": { "hitSeconds": 4, "pitchDegrees": 10, "rollDegrees": 15, "missile": "missile" },
            "path": [ { "xCell": 40, "heightCells": 9, "yCell": 6 }, { "xCell": 6, "heightCells": 1, "yCell": 6 } ],
            "lines": [ { "start": 1, "end": 2, "speaker": "Pilot", "text": "Missile!" } ] },
        "landingIntroAftermath": { "seconds": 10, "wreckage": [ "wreck" ],
            "camera": { "xCell": 7, "yCell": 9, "facingDegrees": 270, "heightStartCells": 0.1, "heightEndCells": 0.4, "rollDegrees": 30 },
            "speaker": { "xCell": 7, "yCell": 7, "deathSeconds": 8 },
            "lines": [ { "start": 4, "end": 5, "speaker": "Doctor", "text": "Listen." } ] } })");
    auto intro = LandingIntro::create(config, map, player);
    ASSERT_TRUE(intro);
    EXPECT_TRUE(intro->crashes());
    EXPECT_FALSE(intro->hasRamp());

    std::vector<std::string> spoken;
    const auto fly = [&](double seconds) {
        for (double time = 0.0; time < seconds - 0.5 * kStep; time += kStep) {
            intro->advance(kStep, [this](const char* file, int, std::stop_token) { sounds.push_back(file); });
            if (const auto* line = intro->startedLine()) {
                spoken.push_back(line->text);
            }
        }
        const auto poses = intro->pose(map);
        intro->carry(sprites, map);
        return poses;
    };
    const auto posed = [](std::span<const ModelPose> poses, std::size_t index) {
        return std::any_of(poses.begin(), poses.end(), [&](const auto& pose) { return pose.modelIndex == index; });
    };

    // At first all is quiet. Nobody sees the wreck or the doctor on the ground.
    auto poses = fly(1.0);
    EXPECT_TRUE(posed(poses, 0));
    EXPECT_FALSE(posed(poses, 1));
    EXPECT_TRUE(posed(poses, 2));
    EXPECT_NEAR(intro->roll(), 0.0, 0.01);
    EXPECT_DOUBLE_EQ(intro->veil().opacity, 0.0);
    EXPECT_GT(sprites.get(0)->x, 25 * kCell); // The pilot is on board.
    EXPECT_DOUBLE_EQ(sprites.get(1)->x, 7 * kCell);
    EXPECT_FALSE(sprites.get(1)->visible);

    EXPECT_TRUE(intro->effects().smoke.empty());
    EXPECT_TRUE(posed(fly(2.5), 1)); // The missile comes closer.
    EXPECT_GT(intro->effects().smoke.size(), 20u); // It leaves a trail.
    EXPECT_FALSE(posed(fly(0.6), 1));
    EXPECT_EQ(intro->effects().bursts.size(), 1u);
    EXPECT_GT(intro->veil().opacity, 0.5);
    EXPECT_GT(intro->veil().color[0], 200);
    fly(1.4);
    EXPECT_GT(std::abs(intro->roll()), 0.05);
    EXPECT_TRUE(intro->flying());

    // The player comes to, near the doctor.
    EXPECT_FALSE(posed(fly(1.0), 2));
    EXPECT_FALSE(intro->flying());
    EXPECT_TRUE(intro->effects().smoke.empty());
    EXPECT_DOUBLE_EQ(intro->veil().opacity, 1.0);
    EXPECT_EQ(intro->veil().color[0], 0);
    EXPECT_DOUBLE_EQ(intro->camera().getY(), 9 * kCell);
    EXPECT_TRUE(sprites.get(1)->visible);
    EXPECT_EQ(sprites.get(1)->activeAnimation, "wounded");
    EXPECT_DOUBLE_EQ(sprites.get(0)->verticalOffset, -11.5 * kCell);
    fly(5.5);
    EXPECT_DOUBLE_EQ(intro->veil().opacity, 0.0);
    fly(2.2);
    EXPECT_EQ(sprites.get(1)->activeAnimation, "death");
    EXPECT_EQ(spoken, (std::vector<std::string>{ "Missile!", "Listen." }));
    EXPECT_LT(this->fly(*intro), 3.0); // It ends by itself.
    intro->setDown(sprites);
    EXPECT_EQ(sprites.get(1)->activeAnimation, "idle"); // The body stays.
    EXPECT_EQ(std::count(sounds.begin(), sounds.end(), "effects/dropship/crash.ogg"), 1);

    // Without the second part, the crash ends the arrival.
    auto alone = config;
    alone.erase("landingIntroAftermath");
    intro = LandingIntro::create(alone, map, player);
    EXPECT_NEAR(this->fly(*intro), 6.0, 3 * kStep);
}

TEST_F(LandingIntroTests, ACarFollowsTheRoad)
{
    addModel("cabin");
    addModel("car");
    addModel("wheel");
    SpriteCollection sprites;
    auto intro = LandingIntro::create(nlohmann::json::parse(R"({ "landingIntroModel": "cabin",
        "landingIntroApproach": { "vehicle": "car",
            "steeringWheel": { "asset": "wheel", "forwardCells": 0.2, "heightCells": 0.3, "rightCells": -0.1, "tiltDegrees": 0 }, "seconds": 8, "pitchDegrees": 0, "lookDown": 0, "hidden": [ "car" ],
            "eyeStart": { "forwardCells": 0, "heightCells": 0.4, "rightCells": -0.1 },
            "eyeEnd": { "forwardCells": 0, "heightCells": 0.4, "rightCells": -0.1 },
            "path": [ { "xCell": 40, "heightCells": 0, "yCell": 60 }, { "xCell": 40, "heightCells": 0, "yCell": 40 },
                { "xCell": 40, "heightCells": 0, "yCell": 20 }, { "xCell": 20, "heightCells": 0, "yCell": 10 },
                { "xCell": 0, "heightCells": 0, "yCell": 10 }, { "xCell": -20, "heightCells": 0, "yCell": 10 } ] } })"), map, player);
    ASSERT_TRUE(intro);
    EXPECT_TRUE(intro->drives());
    EXPECT_FALSE(intro->crashes());
    EXPECT_GT(intro->veil().opacity, 0.99); // It opens from black.

    InstrumentReadings readings;
    const auto drive = [&](double seconds) {
        for (double time = 0.0; time < seconds - 0.5 * kStep; time += kStep) {
            EXPECT_TRUE(intro->advance(kStep, [this](const char* file, int, std::stop_token) { sounds.push_back(file); }));
        }
        const auto poses = intro->pose(map);
        intro->carry(sprites, map);
        intro->measure(readings);
        return poses;
    };
    // North along the first stretch. The parked car stays out of sight.
    const auto poses = drive(1.5);
    ASSERT_EQ(poses.size(), 3u);
    EXPECT_EQ(poses[2].modelIndex, 1u);
    EXPECT_LT(poses[2].transform[13], -kCell);
    // On a straight road the wheel stays almost level. Its hub travels with the car.
    EXPECT_EQ(poses[1].modelIndex, 2u);
    EXPECT_NEAR(poses[1].transform[5], 1.0, 0.01);
    EXPECT_NEAR(readings[InstrumentReadings::Heading], 0.0, 5.0);
    EXPECT_NEAR(readings[InstrumentReadings::Altitude], 0.0, 0.01);
    EXPECT_GT(readings[InstrumentReadings::Speed], 10.0);
    EXPECT_DOUBLE_EQ(intro->veil().opacity, 0.0);
    EXPECT_LT(intro->camera().getX(), 40 * kCell); // The driver sits on the left.

    // In the bend to the left, the hands turn the wheel to the left: what is on its right side goes up.
    const auto fast = readings[InstrumentReadings::Speed];
    const auto bend = drive(2.2);
    const auto heading = readings[InstrumentReadings::Heading] * std::numbers::pi / 180.0;
    const auto& wheel = bend[1].transform;
    const auto& cabin = bend[0].transform;
    const std::array<double, 3> right{ std::cos(heading), 0.0, std::sin(heading) };
    // The same rotation as the cabin, then the turn. The world direction to the right comes from the cabin.
    double rise = 0.0;
    for (std::size_t column = 0; column < 3; ++column) {
        double rest = 0.0;
        for (std::size_t row = 0; row < 3; ++row) {
            rest += cabin[column * 4 + row] * right[row];
        }
        rise += rest * wheel[column * 4 + 1];
    }
    EXPECT_GT(rise, 0.1);

    // Then west, slower toward the end.
    drive(4.0);
    EXPECT_NEAR(readings[InstrumentReadings::Heading], 270.0, 2.0);
    EXPECT_LT(readings[InstrumentReadings::Speed], 0.7 * fast);
    EXPECT_NEAR(fly(*intro), 0.3, 2 * kStep); // No landing after the road.
    EXPECT_TRUE(intro->pose(map).empty());
    EXPECT_EQ(sounds, (std::vector<std::string>{ "effects/car/drive.ogg" }));
}

TEST_F(FootstepsTests, RunningTakesLongerSteps)
{
    const auto walking = walk(10.0, false);
    footsteps.reset();
    EXPECT_GT(walking, walk(10.0, true));
    EXPECT_NEAR(walking, 12, 1);
    EXPECT_FALSE(footsteps.advance(map, { 0, 0 }, { 0, 0 }, false)); // Standing still.
    const auto step = footsteps.advance(map, { 0, 0 }, { 2 * kCell, 0 }, false);
    ASSERT_TRUE(step);
    EXPECT_TRUE(step->file.starts_with("step-wood-"));
}

TEST_F(MissionSummaryTests, TheScoreRewardsEnemiesItemsAndTime)
{
    finish(800.0);
    EXPECT_EQ(summary.totalScore(), 5000 + 2 * 500 + 3 * 100 + 1000 * 5 - 150);
    EXPECT_TRUE(summary.enteringName());
    EXPECT_GT(ticks, 0);
}

TEST_F(MissionSummaryTests, KeepsTheBestFiveAcrossMissions)
{
    for (const auto seconds : { 900.0, 500.0, 700.0, 300.0, 1100.0 }) {
        finish(seconds);
        summary.type('A');
        summary.type('\n');
        summary.type('B');
        summary.erase();
        summary.submitName();
        EXPECT_TRUE(summary.awaitingRestart());
    }
    finish(1500.0);
    EXPECT_TRUE(summary.awaitingRestart()); // Not among the best.
    ASSERT_EQ(summary.leaderboard().size(), 5u);
    EXPECT_EQ(summary.leaderboard().front().seconds, 300.0);
    EXPECT_EQ(summary.leaderboard().front().name, "A");

    finish(100.0);
    summary.skipName();
    EXPECT_EQ(summary.leaderboard().size(), 5u);
    EXPECT_EQ(summary.leaderboard().front().name, "PLAYER");
}

TEST_F(MissionSummaryTests, AStoryAddsItsChaptersAndRecordsTheScoreAtTheEnd)
{
    const auto count = [this](MissionChapter chapter) {
        GameCompletionStats stats;
        stats.totalNodes = stats.destroyedNodes = 2;
        stats.totalSectors = stats.exploredSectors = 3;
        summary.begin(stats, 800.0, file, std::move(chapter));
        for (int step = 0; step < 1000 && !summary.awaitingNextWorld() && !summary.enteringName(); ++step) {
            summary.advance(kStep);
        }
    };
    count({ .title = "BUILDING SECURED", .next = "TAKE THE TRAIN" });
    EXPECT_TRUE(summary.awaitingNextWorld());
    EXPECT_FALSE(std::filesystem::exists(file));
    const auto first = summary.totalScore();
    EXPECT_EQ(first, 5000 + 1000 * 5 + 2 * 250 + 3 * 200);

    count({ .previousScore = first, .previousSeconds = summary.totalSeconds() });
    EXPECT_TRUE(summary.enteringName());
    EXPECT_EQ(summary.totalScore(), 2 * first);
    summary.skipName();
    ASSERT_EQ(summary.leaderboard().size(), 1u);
    EXPECT_EQ(summary.leaderboard().front().seconds, 1600.0);
}

TEST_F(MissionSummaryTests, ADamagedFileCountsAsEmpty)
{
    for (const auto* text : { "not json", R"([ { "name": 7 } ])", "{}" }) {
        std::ofstream(file) << text;
        finish(800.0);
        EXPECT_TRUE(summary.leaderboard().empty());
    }
}

TEST_F(GuideTests, LeadsTowardTheGoal)
{
    EXPECT_FALSE(guide.position(sprites)); // Hidden until the first update.
    run(3.0);
    const auto here = guide.position(sprites);
    ASSERT_TRUE(here);
    EXPECT_GT(here->first, player.getX());
    EXPECT_FALSE(guide.label().empty());
    EXPECT_FALSE(messages.empty());
    EXPECT_EQ(guide.direction(player, map), "Straight ahead");
}

TEST_F(GuideTests, MovesAndTurnsGradually)
{
    constexpr double step = 1.0 / 60.0;
    guide.update(scene(), step);
    auto before = *guide.position(sprites);
    const auto* robot = sprites.get(guide.spriteIndex());
    auto facing = robot->facingRadians;
    WorldMap::Point2d speed{};
    double travelled = 0.0;
    int stops = 0;
    bool moving = false;
    double thrust = 0.0;
    for (int tick = 0; tick < 240; ++tick) {
        const auto [x, y] = player.getPosition();
        const bool walks = tick < 90; // Then the player stops.
        player.setPos({ x + (walks ? 2.2 * kCell * step : 0.0), y });
        guide.update(scene(), step);
        const auto now = *guide.position(sprites);
        const WorldMap::Point2d next{ (now.first - before.first) / step, (now.second - before.second) / step };
        const auto change = std::hypot(next.first - speed.first, next.second - speed.second) / kCell;
        EXPECT_LT(change, 50.0 * step) << "A jerk at step " << tick;
        EXPECT_LT(std::abs(std::remainder(robot->facingRadians - facing, 2 * std::numbers::pi)), 7.1 * step);
        const auto pace = std::hypot(next.first, next.second) / kCell;
        stops += moving && pace < 0.02;
        moving = pace > (moving ? 0.02 : 0.3);
        thrust = std::max(thrust, robot->thrust);
        travelled += pace * step;
        speed = next;
        before = now;
        facing = robot->facingRadians;
    }
    EXPECT_GT(travelled, 2.0);
    EXPECT_LE(stops, 2);
    EXPECT_GT(thrust, 0.8);
    EXPECT_LE(thrust, 1.0);
    EXPECT_LT(robot->thrust, 0.05) << "The jets rest when it does.";
}

TEST_F(GuideTests, LeadsToAlienNodesBeforeTheGoal)
{
    const auto world = nlohmann::json::parse(R"({
        "gameGoal": { "layer": "hall", "row": 6, "column": 10 },
        "mission": { "nodeSpriteSet": "node", "exitObjective": "Board the train" },
        "layers": [ { "id": "hall", "spriteInstances": [
            { "name": "a", "spriteSet": "node", "explosive": true } ] } ] })");
    mission.load("world", world);
    Sprite node;
    node.x = 2.5 * kCell;
    node.y = 10.5 * kCell;
    RuntimeSpriteInfo prop;
    prop.spriteIndex = sprites.add(node);
    prop.spriteSet = "node";
    prop.persistenceKey = "world|hall|a";
    combat.props.push_back(prop);
    run(1.0);
    EXPECT_EQ(guide.label(), "Destroy the alien node");
    EXPECT_EQ(guide.direction(player, map), "Turn right");

    combat.props.front().consumed = true;
    combat.ledger.exploded["world|hall|a"] = true;
    run(1.0);
    EXPECT_EQ(guide.label(), "Board the train");
}

TEST_F(GuideTests, LeadsThroughThePassageToTheNextLevel)
{
    const auto world = nlohmann::json::parse(R"({
        "gameGoal": { "layer": "sewers", "row": 6, "column": 10 },
        "mission": { "exitObjective": "Climb down the manhole" },
        "layers": [ { "id": "hall" }, { "id": "gym", "name": "Gym" }, { "id": "sewers" } ],
        "layerTransitions": [ { "fromLayer": "hall", "toLayer": "gym", "passage": { "row": 10, "column": 2 } } ] })");
    mission.load("world", world);
    lifts.load(world);
    run(1.0);
    EXPECT_EQ(guide.label(), "Escape to Gym"); // The goal is farther away.
    EXPECT_EQ(guide.direction(player, map), "Turn right");
}

TEST_F(GuideTests, RemarksOnceOnWhatThePlayerSees)
{
    const auto place = player.getPosition();
    const double x = place.first / kCell, y = place.second / kCell;
    const auto remark = [](const char* layer, double column, double row, const char* text) {
        return nlohmann::json{ { "layer", layer }, { "xCell", column }, { "yCell", row }, { "radiusCells", 1.5 }, { "text", text } };
    };
    mission.load("world", { { "gameGoal", { { "layer", "hall" }, { "row", 6 }, { "column", 10 } } },
        { "layers", { { { "id", "hall" } } } },
        { "mission", { { "remarks", { remark("hall", x, y, "Look at this."), remark("attic", x, y, "Not here."),
            remark("hall", x + 4.0, y, "Too far.") } } } } });
    run(30.0);
    EXPECT_EQ(std::count(messages.begin(), messages.end(), "Look at this."), 1);
    EXPECT_EQ(std::count(messages.begin(), messages.end(), "Not here."), 0);
    EXPECT_EQ(std::count(messages.begin(), messages.end(), "Too far."), 0);
}

TEST_F(GuideTests, ProjectsTheMapOnlyAfterAComputer)
{
    run(1.0);
    guide.toggleProjection();
    run(3.0);
    EXPECT_FALSE(guide.hologram());
    kit.mapUnlocked = true;
    run(3.0);
    EXPECT_TRUE(guide.hologram());
    guide.enterLevel();
    EXPECT_FALSE(guide.present());
    EXPECT_FALSE(guide.hologram());
}

TEST(StoryWorldTests, EveryOpenDoorLetsThePlayerThrough)
{
    int doors = 0;
    for (const std::string name : { "school" }) {
        std::ifstream input(std::filesystem::path(NURCADE_REPO_DIR "/res/worlds/demo_embedded") / (name + ".world.json"), std::ios::binary);
        auto world = nlohmann::json::parse(input);
        // This is about the walls. Without the furniture the test is quick.
        world.erase("modelAssets");
        world.erase("spriteModels");
        for (auto& layer : world.at("layers")) {
            layer.erase("models");
        }
        for (const auto& layer : world.at("layers")) {
            WorldMap map;
            const auto id = layer.at("id").get<std::string>();
            const auto loaded = WorldJsonLoader{}.loadFromDocument(world, map, id);
            ASSERT_TRUE(loaded.success) << name << ' ' << (loaded.errors.empty() ? "" : loaded.errors.front());
            const auto cell = static_cast<double>(map.getCellDx());
            for (int row = 0; row < map.getRowCount(); ++row) {
                for (int column = 0; column < map.getColCount(); ++column) {
                    const auto* block = map.blockAtCell(row, column);
                    if (!block || !block->door.enabled || block->walls.empty() || !block->walls.front().footprint) {
                        continue;
                    }
                    const auto& leaf = *block->walls.front().footprint;
                    const bool alongX = leaf.maxX - leaf.minX < leaf.maxZ - leaf.minZ;
                    map.forceDoorOpenAt(row, column);
                    const WorldMap::Point2d middle{ (column + 0.5) * cell, (row + 0.5) * cell };
                    const auto reach = 0.7 * cell;
                    const WorldMap::Point2d from{ middle.first - (alongX ? reach : 0.0), middle.second - (alongX ? 0.0 : reach) };
                    const WorldMap::Point2d to{ middle.first + (alongX ? reach : 0.0), middle.second + (alongX ? 0.0 : reach) };
                    const auto place = name + ' ' + id + " row " + std::to_string(row) + " column " + std::to_string(column);
                    EXPECT_FALSE(map.blocksMovement(from, to, 0.1 * cell)) << place;
                    EXPECT_FALSE(map.blocksAttack(from, to)) << place;
                    EXPECT_FALSE(map.blocksLineOfSight(from, to)) << place;
                    ++doors;
                }
            }
        }
    }
    EXPECT_GT(doors, 5);
}
