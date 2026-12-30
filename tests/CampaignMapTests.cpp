#include "CampaignMap.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Event = CampaignMap::Event;

class MapCanvas final : public HudCanvas {
public:
    void fill(const HudRect&, HudColor) override {}
    void frame(const HudRect& area, HudPen) override { boxes.push_back(area); }
    void ellipse(const HudRect&, std::optional<HudColor>, HudPen) override {}
    void polygon(const std::vector<HudPoint>& corners, std::optional<HudColor>, HudPen) override { shapes.push_back(corners); }
    void line(const std::vector<HudPoint>& points, HudPen) override
    {
        for (const auto& point : points) farthest = std::max(farthest, point.x);
    }
    int measure(const std::string& text, HudFont) override { return static_cast<int>(text.size()) * 10; }
    void write(int, int, const std::string& text, HudColor, HudFont) override { texts.push_back(text); }
    void writeIn(const HudRect&, const std::string& text, HudColor, HudFont) override { texts.push_back(text); }
    void picture(const Texture&, const HudRect& area) override { pictures.push_back(area); }
    void icon(const Texture&, const HudRect&, HudColor) override {}
    void beginClip(const HudRect&) override {}
    void endClip() override {}

    bool says(const std::string& words) const { return std::ranges::find(texts, words) != texts.end(); }

    std::vector<std::string> texts;
    std::vector<HudRect> boxes, pictures;
    std::vector<std::vector<HudPoint>> shapes;
    int farthest = 0;
};

struct CampaignMapTests : ::testing::Test {
    MapCanvas draw(const HudRect& area = { 0, 0, 1600, 900 }) const
    {
        MapCanvas canvas;
        map.draw(canvas, area);
        return canvas;
    }

    const GameInfo game{ .title = "A game", .places = {
        { "First", "one.world.json", { 0.1, 0.5 } },
        { "Second", "two.world.json", { 0.5, 0.5 }, { { 0.3, 0.7 } } },
        { "Third", "three.world.json", { 0.98, 0.5 } } } };
    CampaignMap map;
};

} // namespace

TEST_F(CampaignMapTests, StrikesTheFinishedMissionAndLeadsToTheNext)
{
    map.open(game, nullptr, 1);
    EXPECT_TRUE(draw().shapes.empty()) << "No hole yet.";
    int shots = 0;
    for (int step = 0; step < 15; ++step) shots += map.advance(0.1) == Event::Shot;
    EXPECT_EQ(shots, 1);
    const auto struck = draw();
    ASSERT_EQ(struck.shapes.size(), 2U) << "The torn edge and the hole.";
    EXPECT_NEAR(struck.shapes[0][0].x, 160, 25);
    EXPECT_FALSE(struck.says("Enter: go on"));

    for (int step = 0; step < 15; ++step) shots += map.advance(0.1) == Event::Shot;
    const auto halfway = draw().farthest;
    for (int step = 0; step < 15; ++step) shots += map.advance(0.1) == Event::Shot;
    EXPECT_EQ(shots, 1);
    EXPECT_TRUE(draw().says("Enter: go on"));
    EXPECT_GE(draw().farthest, halfway);
    EXPECT_TRUE(map.press());
}

TEST_F(CampaignMapTests, EnterTakesTheSceneToItsEndFirst)
{
    map.open(game, nullptr, 2);
    EXPECT_EQ(draw().shapes.size(), 2U) << "The first mission already has its hole.";
    map.advance(0.2);
    EXPECT_FALSE(map.press());
    EXPECT_EQ(map.advance(0.1), Event::None) << "The shot is over.";
    EXPECT_EQ(draw().shapes.size(), 4U);
    EXPECT_TRUE(map.press());
}

TEST_F(CampaignMapTests, StartsWithTheFirstMissionAndEndsAfterTheLast)
{
    map.open(game, nullptr, 0);
    EXPECT_EQ(map.advance(3.0), Event::None);
    EXPECT_TRUE(draw().shapes.empty());
    EXPECT_TRUE(map.press());

    map.open(game, nullptr, 9);
    map.advance(1.1);
    map.advance(1.5);
    EXPECT_TRUE(draw().says("The campaign is complete"));
    EXPECT_EQ(draw().shapes.size(), 6U);
    map.close();
    EXPECT_FALSE(map.press());

    map.open({ .title = "Without a map" }, nullptr, 0);
    EXPECT_FALSE(map.isOpen());
}

TEST_F(CampaignMapTests, KeepsTheWholePictureAndTheNamesInTheWindow)
{
    map.open(game, std::make_shared<Texture>(1600, 900), 0);
    for (const HudRect& area : { HudRect{ 0, 0, 1024, 768 }, HudRect{ 10, 20, 2570, 1100 }, HudRect{ 0, 0, 300, 200 } }) {
        const auto canvas = draw(area);
        ASSERT_EQ(canvas.pictures.size(), 1U);
        const auto& picture = canvas.pictures.front();
        EXPECT_NEAR(static_cast<double>(picture.width()) / picture.height(), 16.0 / 9.0, 0.02);
        for (const auto& box : canvas.boxes) {
            EXPECT_GE(box.left, area.left);
            EXPECT_LE(box.right, area.right);
        }
        EXPECT_TRUE(picture.left >= area.left && picture.right <= area.right && picture.top >= area.top && picture.bottom <= area.bottom);
    }
}

TEST_F(CampaignMapTests, KnowsTheMissionsByTheirFiles)
{
    EXPECT_EQ(missionsBefore(game, std::filesystem::path("worlds") / "three.world.json"), 2U);
    EXPECT_FALSE(missionsBefore(game, "elsewhere.world.json"));
}

TEST(CampaignMapFileTests, ReadsTheMapOfAGame)
{
    const auto directory = std::filesystem::path(::testing::TempDir()) / "nurcade-campaign-map";
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "one.json") << "{}";
    const auto read = [&](const std::string& map) {
        std::ofstream(directory / "game.json") << R"({ "title": "A", "saves": "A", "firstWorld": "one.json", "map": )" << map << "}";
        return readGameInfo(directory / "game.json");
    };
    const auto game = read(R"({ "picture": "map.jpg", "shot": "shot.wav", "places": [
        { "name": "First", "world": "one.json", "at": [0.25, 0.5], "route": [[0, 0], [1, 1]], "label": [0.3, 0.4] }] })");
    EXPECT_EQ(game.map, directory / "map.jpg");
    EXPECT_EQ(game.mapShot, directory / "shot.wav");
    ASSERT_EQ(game.places.size(), 1U);
    EXPECT_EQ(game.places[0].at.x, 0.25);
    EXPECT_EQ(game.places[0].route.size(), 2U);
    EXPECT_TRUE(game.places[0].label);
    for (const auto* map : { "3", "{}", R"({ "places": [] })", R"({ "places": [{ "name": "First", "world": "one.json" }] })",
             R"({ "places": [{ "name": "First", "world": "one.json", "at": [0.5] }] })",
             R"({ "places": [{ "name": "First", "world": "one.json", "at": [0.5, 7] }] })" }) {
        EXPECT_THROW(read(map), std::runtime_error) << map;
    }
    std::filesystem::remove_all(directory);
}
