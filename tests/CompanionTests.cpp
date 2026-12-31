// The rescue of a captive, and the voices of those who speak.
#include "Arsenal.h"
#include "Companion.h"
#include "Lifts.h"
#include "Mission.h"
#include "MissionPanel.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "Voice.h"
#include "WorldMap.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;
constexpr double kStep = 0.05;

// A prison: the cell is in the hall and the lift at its other end goes to the roof.
struct CompanionTests : ::testing::Test {
    CompanionTests()
    {
        const auto world = nlohmann::json::parse(R"({
            "gameGoal": { "layer": "roof", "row": 6, "column": 10 },
            "mission": { "exitName": "Extraction", "exitObjective": "Board the dropship",
                "captive": { "name": "Dr. Marsh", "thanks": "At last." } },
            "layers": [
                { "id": "hall", "spriteInstances": [
                    { "name": "mission_captive", "spriteSet": "scientist", "xCell": 6.5, "yCell": 6.5 },
                    { "name": "red_key", "spriteSet": "item_key_red" } ] },
                { "id": "roof", "name": "Roof", "spriteInstances": [
                    { "name": "mission_companion", "spriteSet": "scientist", "xCell": 1.5, "yCell": 1.5 } ] } ],
            "layerTransitions": [ { "fromLayer": "hall", "toLayer": "roof",
                "trigger": { "blockId": "0", "row": 1, "column": 10 } } ] })");
        mission.load("world", world);
        lifts.load(world);
        std::vector<Cell> cells(12 * 12, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 12, 12));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
        arrive("hall", 6.5, 6.5);
        stand(2.5, 6.5);
    }

    void arrive(const std::string& level, double column, double row)
    {
        layer = level;
        sprites.clear();
        Sprite body;
        body.x = column * kCell;
        body.y = row * kCell;
        body.collisionRadius = 0.11 * kCell;
        body.visible = true;
        companion.enterLevel(sprites, sprites.add(body));
    }

    void stand(double column, double row) { player.setPos({ column * kCell, row * kCell }); }
    double apart() const
    {
        const auto& body = sprites.all().front();
        return std::hypot(body.x - player.getX(), body.y - player.getY()) / kCell;
    }

    void run(double seconds)
    {
        for (double time = 0.0; time < seconds; time += kStep) {
            companion.update({ player, map, sprites, combat, life, kit, arsenal, mission, lifts, layer },
                combat.ledger, kStep);
        }
    }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    SpriteCollection sprites;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
    PlayerKit kit;
    Arsenal arsenal;
    Mission mission;
    Lifts lifts;
    std::string layer;
    std::vector<std::string> said;
    Companion companion{ [this](const std::string& message) { said.push_back(message); } };
};

// The strength of one frequency.
double tone(const std::vector<short>& samples, int rate, double hz)
{
    double real = 0.0;
    double imaginary = 0.0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto angle = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate;
        real += samples[i] * std::cos(angle);
        imaginary += samples[i] * std::sin(angle);
    }
    return std::hypot(real, imaginary) / static_cast<double>(samples.size());
}

} // namespace

TEST_F(CompanionTests, WaitsInTheCellUntilThePlayerComes)
{
    run(3.0);
    EXPECT_TRUE(sprites.all().front().visible);
    EXPECT_DOUBLE_EQ(sprites.all().front().x, 6.5 * kCell);
    EXPECT_FALSE(companion.position(sprites));
    EXPECT_FALSE(combat.ledger.captiveFreed);
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Find the red key");
    kit.addKey("red");
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Free Dr. Marsh");
    EXPECT_EQ(mission.goalState("roof", 6, 10, kit, combat), GoalState::Locked);
    EXPECT_NE(lockedGoalMessage(mission.plan(), mission.stats(combat)).find("Dr. Marsh"), std::string::npos);

    stand(5.7, 6.5);
    run(kStep);
    EXPECT_TRUE(combat.ledger.captiveFreed);
    EXPECT_EQ(said, std::vector<std::string>{ "At last." });
    EXPECT_TRUE(companion.talking());
    EXPECT_EQ(mission.objective(kit, lifts, combat), "Board the dropship");
    EXPECT_EQ(mission.goalState("roof", 6, 10, kit, combat), GoalState::Reached);
    EXPECT_EQ(missionProgress(mission.stats(combat)), "RESCUED");
}

TEST_F(CompanionTests, AWallKeepsThemCaptive)
{
    std::vector<Cell> cells(12 * 12, 0);
    cells[6 * 12 + 5] = 1;
    ASSERT_TRUE(map.setCells(cells.data(), 12, 12));
    stand(4.9, 6.5);
    sprites.get(0)->x = 6.2 * kCell;
    companion.enterLevel(sprites, 0);
    run(1.0);
    EXPECT_FALSE(combat.ledger.captiveFreed);
}

TEST_F(CompanionTests, FollowsAroundCornersAtADistance)
{
    stand(5.7, 6.5);
    run(kStep);
    std::vector<Cell> cells(12 * 12, 0);
    for (int column = 0; column < 9; ++column) {
        cells[4 * 12 + column] = 1; // A wall with a passage at its end.
    }
    ASSERT_TRUE(map.setCells(cells.data(), 12, 12));
    double farthest = 0.0;
    const auto walk = [&](double fromX, double fromY, double toX, double toY) {
        const auto length = std::hypot(toX - fromX, toY - fromY);
        for (double done = 0.0; done < length; done += 3.0 * kStep) {
            stand(fromX + (toX - fromX) * done / length, fromY + (toY - fromY) * done / length);
            run(kStep);
            farthest = std::max(farthest, apart());
        }
    };
    walk(5.7, 6.5, 9.5, 6.5);
    walk(9.5, 6.5, 9.5, 2.5);
    walk(9.5, 2.5, 3.5, 2.5);
    run(2.0);
    EXPECT_LT(farthest, 3.0);
    EXPECT_LT(apart(), 1.0);
    EXPECT_GT(apart(), 0.4);
}

TEST_F(CompanionTests, RidesTheLiftAndArrivesWithThePlayer)
{
    combat.ledger.captiveFreed = true;
    arrive("hall", 6.5, 6.5);
    stand(8.5, 1.5);
    run(1.0);
    EXPECT_LT(apart(), 1.2); // Not in the cell any more.
    EXPECT_TRUE(said.empty());
    stand(10.5, 1.5);
    run(kStep);
    EXPECT_TRUE(companion.boarding());
    run(3.0);
    EXPECT_FALSE(companion.boarding());
    EXPECT_LT(apart(), 0.5);

    arrive("roof", 1.5, 1.5);
    stand(6.5, 6.5);
    run(0.5);
    ASSERT_TRUE(companion.position(sprites));
    EXPECT_LT(apart(), 1.2);
}

TEST_F(CompanionTests, AnotherLevelIsEmptyBeforeTheRescue)
{
    arrive("roof", 1.5, 1.5);
    stand(1.5, 1.6);
    run(1.0);
    EXPECT_FALSE(sprites.all().front().visible);
    EXPECT_FALSE(combat.ledger.captiveFreed);
}

TEST(VoiceTests, EverySpeakerSoundsDifferent)
{
    const auto guide = voiceStyle(Voice::Guide);
    const auto pilot = voiceStyle(Voice::Pilot);
    const auto player = voiceStyle(Voice::Player);
    const auto captive = voiceStyle(Voice::Captive);
    EXPECT_LT(pilot.pitch, player.pitch);
    EXPECT_LT(player.pitch, 0.92 * guide.pitch);
    EXPECT_GT(captive.pitch, 1.08 * guide.pitch);
    const auto doctor = voiceStyle(Voice::Doctor);
    EXPECT_LT(player.pitch, doctor.pitch);
    EXPECT_LT(doctor.pitch, guide.pitch);
    EXPECT_EQ(voiceFromName("doctor"), Voice::Doctor);
    EXPECT_EQ(voiceFromName("captive_man"), Voice::CaptiveMan);
    EXPECT_TRUE(pilot.machine);
    EXPECT_FALSE(guide.machine || player.machine || captive.machine);
    EXPECT_EQ(voiceFromName("pilot"), Voice::Pilot);
    EXPECT_EQ(voiceFromName("player"), Voice::Player);
    EXPECT_FALSE(voiceFromName(""));

    // The pitch changes without changing the tempo.
    EXPECT_NEAR(player.modelSpeed() * player.playbackRate(22050) / 22050.0, player.tempo, 1e-3);
}

TEST(VoiceTests, ReadsInTheLanguageOfThePlayer)
{
    const auto guide = voiceModel(Voice::Guide, Language::Italian);
    const auto captive = voiceModel(Voice::Captive, Language::Italian);
    EXPECT_EQ(guide, captive) << "The same woman reads for both,";
    EXPECT_NE(voiceStyle(Voice::Guide, Language::Italian).pitch, voiceStyle(Voice::Captive, Language::Italian).pitch)
        << "but they do not sound the same.";
    for (const auto voice : { Voice::Pilot, Voice::Player, Voice::Doctor }) {
        EXPECT_NE(voiceModel(voice, Language::Italian), guide);
        EXPECT_NE(voiceModel(voice, Language::Italian), voiceModel(voice, Language::English));
    }

    const std::vector<float> speech{ 0.25f, -0.5f, 0.9f };
    EXPECT_EQ(shapeVoice(speech, 16000, {}, 2.0f), (std::vector<short>{ 16383, -32767, 32767 }));
}

TEST(VoiceTests, OnlyTheMachineRings)
{
    constexpr int rate = 22050;
    std::vector<float> speech(rate);
    for (std::size_t i = 0; i < speech.size(); ++i) {
        speech[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 500.0 * static_cast<double>(i) / rate));
    }
    const auto plain = shapeVoice(speech, rate, voiceStyle(Voice::Player));
    const auto machine = shapeVoice(speech, rate, voiceStyle(Voice::Pilot));
    ASSERT_EQ(plain.size(), speech.size());
    ASSERT_EQ(machine.size(), speech.size());
    EXPECT_GT(tone(plain, rate, 500.0), 7000.0);
    EXPECT_LT(tone(plain, rate, 552.0), 50.0);
    EXPECT_GT(tone(machine, rate, 552.0), 500.0);
    EXPECT_GT(tone(machine, rate, 500.0), 2000.0);
    EXPECT_LT(*std::max_element(machine.begin(), machine.end()), 32767);
}
