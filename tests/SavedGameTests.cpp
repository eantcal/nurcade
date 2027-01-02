#include "SavedGame.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

struct SavedGameTests : ::testing::Test {
    SavedGameTests()
        : directory(std::filesystem::temp_directory_path()
            / (std::string("nurcade-") + ::testing::UnitTest::GetInstance()->current_test_info()->name()))
        , file(directory / "savegame.json")
    {
        std::filesystem::remove_all(directory);
        std::filesystem::create_directories(directory);
    }
    ~SavedGameTests() override { std::filesystem::remove_all(directory); }

    void write(const std::string& text) { std::ofstream(file, std::ios::binary) << text; }

    std::filesystem::path directory;
    std::filesystem::path file;
};

SavedGame game()
{
    SavedGame saved;
    saved.world = std::filesystem::path(u8"/games/citt\u00e0/office.world.json");
    saved.label = "Storage";
    saved.difficulty = Difficulty::Veteran;
    saved.hour = 21.25;
    saved.missionSeconds = 321.5;
    saved.livesRemaining = 2;
    saved.energyPointSeconds = 12.0;
    saved.campaign = { 4500, 600.0, { { { "knife.json", true, 0, 0 } }, "" }, true, false };
    saved.recovery.valid = true;
    saved.recovery.layerId = "roof";
    auto& now = saved.current;
    now.valid = true;
    now.layerId = "storage";
    now.playerX = 1234.0;
    now.playerY = 567.0;
    now.playerAlpha = 90;
    now.playerSlope = -7;
    now.playerCenterProj = 0.4;
    now.combatStats = { 100.0, 63.0 };
    now.kit.keys = { "red", "blue" };
    now.kit.mapUnlocked = now.kit.flashlight = now.kit.flashlightOn = true;
    now.kit.flashlightCharge = 0.375;
    now.ledger.consumed["a.json|storage|medikit"] = true;
    now.ledger.exploded["a.json|storage|barrel"] = true;
    now.ledger.propHealth["a.json|storage|crate"] = 12.5;
    now.ledger.actors["a.json|storage|guard"] = { 10.0, 20.0, 1.5, 0.0, true, true, true };
    now.ledger.visitedLayers = { "roof", "storage" };
    now.ledger.openPortals = { "a.json|storage|node" };
    now.weapons = { { { "rifle.json", true, 17, 90 }, { "plasma.json", false, 4, 12 } }, "rifle.json" };
    return saved;
}

} // namespace

TEST_F(SavedGameTests, BringsEverythingBackFromTheFile)
{
    writeSavedGame(file, game());
    writeSavedGame(file, game()); // Replaces the previous one.
    const auto read = readSavedGame(file);
    ASSERT_TRUE(read);
    const auto expected = game();
    EXPECT_EQ(read->world, expected.world);
    EXPECT_EQ(read->label, "Storage");
    EXPECT_EQ(read->difficulty, Difficulty::Veteran);
    EXPECT_DOUBLE_EQ(read->hour, 21.25);
    EXPECT_DOUBLE_EQ(read->missionSeconds, 321.5);
    EXPECT_EQ(read->livesRemaining, 2);
    EXPECT_DOUBLE_EQ(read->energyPointSeconds, 12.0);
    EXPECT_EQ(read->campaign.score, 4500);
    ASSERT_EQ(read->campaign.weapons.entries.size(), 1u);
    EXPECT_EQ(read->recovery.layerId, "roof");

    const auto& now = read->current;
    EXPECT_TRUE(now.valid);
    EXPECT_EQ(now.layerId, "storage");
    EXPECT_DOUBLE_EQ(now.playerX, 1234.0);
    EXPECT_EQ(now.playerAlpha, 90);
    EXPECT_EQ(now.playerSlope, -7);
    EXPECT_DOUBLE_EQ(now.combatStats.health, 63.0);
    EXPECT_EQ(now.kit.keys, expected.current.kit.keys);
    EXPECT_TRUE(now.kit.flashlightOn);
    EXPECT_DOUBLE_EQ(now.kit.flashlightCharge, 0.375);
    EXPECT_EQ(now.ledger.consumed, expected.current.ledger.consumed);
    EXPECT_EQ(now.ledger.exploded, expected.current.ledger.exploded);
    EXPECT_EQ(now.ledger.propHealth, expected.current.ledger.propHealth);
    EXPECT_EQ(now.ledger.visitedLayers, expected.current.ledger.visitedLayers);
    EXPECT_EQ(now.ledger.openPortals, expected.current.ledger.openPortals);
    const auto& guard = now.ledger.actors.at("a.json|storage|guard");
    EXPECT_TRUE(guard.dead);
    EXPECT_DOUBLE_EQ(guard.y, 20.0);
    ASSERT_EQ(now.weapons.entries.size(), 2u);
    EXPECT_EQ(now.weapons.entries[0].ammoInMagazine, 17);
    EXPECT_FALSE(now.weapons.entries[1].unlocked);
    EXPECT_EQ(now.weapons.activeFile, "rifle.json");
}

TEST_F(SavedGameTests, FollowsAWorldThatHasMoved)
{
    const auto stored = SavedGame::withoutWorld(game().current, "a.json");
    EXPECT_TRUE(stored.ledger.consumed.contains("|storage|medikit"));
    const auto moved = SavedGame::forWorld(stored, "other/b.json");
    EXPECT_TRUE(moved.ledger.consumed.contains("other/b.json|storage|medikit"));
    EXPECT_TRUE(moved.ledger.actors.contains("other/b.json|storage|guard"));
    EXPECT_TRUE(moved.ledger.openPortals.contains("other/b.json|storage|node"));

    const auto saved = game();
    EXPECT_THROW(saved.findWorld(directory), std::runtime_error);
    std::ofstream(directory / "office.world.json") << "{}";
    EXPECT_EQ(saved.findWorld(directory), directory / "office.world.json");
}

TEST_F(SavedGameTests, RefusesFilesThatItCannotRead)
{
    EXPECT_FALSE(readSavedGame(file));
    for (const auto* text : { "", "{", "[]", "{}", R"({"version": 99})", R"({"version": 1, "world": 5})" }) {
        write(text);
        EXPECT_THROW(readSavedGame(file), std::runtime_error) << text;
    }
    EXPECT_THROW(writeSavedGame(directory / "missing" / "savegame.json", game()), std::runtime_error);
}
