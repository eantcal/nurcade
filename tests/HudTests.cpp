#include "Arsenal.h"
#include "Combat.h"
#include "Hud.h"
#include "Lifts.h"
#include "MapHologram.h"
#include "MissionSummary.h"
#include "Pickups.h"
#include "Player.h"
#include "PlayerLife.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

// Remembers the texts and pictures, and checks that everything stays inside the view.
class RecordingCanvas final : public HudCanvas {
public:
    void fill(const HudRect& area, HudColor) override { inside(area); }
    void frame(const HudRect& area, HudPen) override { inside(area); }
    void ellipse(const HudRect&, std::optional<HudColor>, HudPen) override { ++ellipses; }
    void polygon(const std::vector<HudPoint>&, std::optional<HudColor>, HudPen) override {}
    void line(const std::vector<HudPoint>&, HudPen) override {}
    int measure(const std::string& text, HudFont) override { return static_cast<int>(text.size()) * 7; }
    void write(int x, int, const std::string& text, HudColor, HudFont) override
    {
        texts.push_back(text);
        rights.push_back(x + static_cast<int>(text.size()) * 7);
    }
    void writeIn(const HudRect& area, const std::string& text, HudColor, HudFont) override
    {
        inside(area);
        texts.push_back(text);
    }
    void picture(const Texture&, const HudRect& area) override { inside(area), ++pictures; }
    void icon(const Texture&, const HudRect& area, HudColor) override { inside(area), ++pictures; }
    void beginClip(const HudRect&) override { ++clips; }
    void endClip() override { --clips; }

    bool shows(const std::string& text) const { return std::find(texts.begin(), texts.end(), text) != texts.end(); }

    HudRect viewport{ 0, 0, 1280, 720 };
    std::vector<std::string> texts;
    std::vector<int> rights; // Where each line written at a point ends.
    int pictures = 0;
    int ellipses = 0;
    int clips = 0;

private:
    void inside(const HudRect& area) const
    {
        EXPECT_GE(area.left, viewport.left);
        EXPECT_GE(area.top, viewport.top);
        EXPECT_LE(area.right, viewport.right);
        EXPECT_LE(area.bottom, viewport.bottom);
    }
};

struct HudTests : ::testing::Test {
    HudTests()
    {
        const std::vector<Cell> cells(4 * 4, 0);
        EXPECT_TRUE(map.setCells(cells.data(), 4, 4));
        map.resizeCell(64, 64);
    }

    void draw(std::uint64_t nowMs = 0)
    {
        canvas = {};
        drawHud(canvas, canvas.viewport, {
            .minimap = { map, player, sprites, combat, kit, lifts, layer },
            .mapProjected = mapProjected,
            .life = life,
            .arsenal = arsenal,
            .events = events,
            .nowMs = nowMs,
            .clock = "08:30",
            .objective = "Find the blue key"
        });
        EXPECT_EQ(canvas.clips, 0);
    }

    WorldMap map;
    Player player{ 96, 96, 60, 320, 200 };
    SpriteCollection sprites;
    PlayerLife life;
    ActorSounds sounds;
    Combat combat{ life, sounds };
    PlayerKit kit;
    Arsenal arsenal;
    Lifts lifts;
    EventLog events;
    std::string layer = "a";
    bool mapProjected = false;
    RecordingCanvas canvas;
};

} // namespace

TEST(MissionSummaryHudTests, CountsAndPointsStandInColumns)
{
    MissionSummary summary;
    summary.begin({ .totalEnemies = 19, .killedEnemies = 19, .totalItems = 31, .acquiredItems = 3, .totalDestructibleProps = 14, .destroyedProps = 5 },
        282.0, "", { .next = "TAKE THE LIFT", .previousScore = 120500 });
    for (int step = 0; step < 1000 && !summary.awaitingNextWorld(); ++step) summary.advance(1.0 / 30.0);
    RecordingCanvas canvas;
    summary.draw(canvas, canvas.viewport);
    const auto right = [&](const std::string& text) {
        const auto found = std::find(canvas.texts.begin(), canvas.texts.end(), text);
        EXPECT_NE(found, canvas.texts.end()) << text;
        return found == canvas.texts.end() ? 0 : canvas.rights[static_cast<std::size_t>(found - canvas.texts.begin())];
    };
    EXPECT_EQ(right("04:42"), right("19/19"));
    EXPECT_EQ(right("3/31"), right("5/14"));
    EXPECT_EQ(right("19/19"), right("5/14"));
    EXPECT_EQ(right("+9500"), right("-750"));
    EXPECT_EQ(right("+300"), right("+120500"));
    EXPECT_EQ(right(std::to_string(summary.totalScore())), right("+5000"));
}

TEST_F(HudTests, ShowsTheLanguageOfThePlayer)
{
    const auto folder = std::filesystem::temp_directory_path() / "nurcade-hud-language";
    std::filesystem::create_directories(folder / "languages");
    std::ofstream(folder / "languages" / "it-player.json") << R"({ "Find the {} key": "Trova la chiave {}", "blue": "blu",
        "TIME {}": "ORA {}", "LIVES {}": "VITE {}", "Take the lift to {}.": "Prendi l'ascensore per: {}.",
        "Watch for guards.": "Attento alle guardie." })";
    loadWorldTexts(folder);
    setLanguage(Language::Italian);
    draw();
    const auto lines = wrapText(canvas, "Take the lift to Church. Watch for guards.", 1000, HudFont::Small);
    setLanguage(Language::English);
    loadWorldTexts({});
    std::filesystem::remove_all(folder);
    for (const auto* text : { "Trova la chiave blu", "ORA 08:30", "VITE 3" }) {
        EXPECT_TRUE(canvas.shows(text)) << text;
    }
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines.front(), "Prendi l'ascensore per: Church. Attento alle guardie.");
}

TEST_F(HudTests, ShowsTheStateOfThePlayer)
{
    life.stats.health = 41.6;
    draw();
    for (const auto* text : { "Find the blue key", "TIME 08:30", "ENERGY 42/100", "LIVES 3" }) {
        EXPECT_TRUE(canvas.shows(text)) << text;
    }
    EXPECT_FALSE(canvas.shows("N")) << "The map is still unknown.";
    kit.mapUnlocked = true;
    draw();
    EXPECT_TRUE(canvas.shows("N"));
}

TEST_F(HudTests, TheCornerMapGivesWayToTheHologram)
{
    kit.mapUnlocked = true;
    mapProjected = true;
    draw();
    EXPECT_FALSE(canvas.shows("N"));
    EXPECT_TRUE(canvas.shows("TIME 08:30"));
}

TEST_F(HudTests, TheHologramShowsTheWayAndOnlyWhatTheComputersUnlocked)
{
    const auto paint = [this](const std::vector<std::pair<double, double>>& route) {
        Texture image;
        paintMapHologram(image, { map, player, sprites, combat, kit, lifts, layer }, route, 0.5);
        return image;
    };
    const auto differs = [](const Texture& a, const Texture& b, double x, double y) {
        // Cells are 64 units and the map has four of them.
        const auto column = static_cast<std::uint32_t>(14 + x / 256 * (kHologramWidth - 28));
        const auto row = static_cast<std::uint32_t>(14 + y / 256 * (kHologramWidth - 28));
        return a.getPixel(column, row) != b.getPixel(column, row);
    };
    const auto plain = paint({});
    EXPECT_EQ(kHologramWidth, static_cast<int>(plain.width()));
    EXPECT_EQ(kHologramHeight, static_cast<int>(plain.height()));
    EXPECT_TRUE(plain.hasAlpha());
    EXPECT_EQ(0u, plain.getPixel(0, kHologramHeight - 1) >> 24) << "Only the beam below the map.";

    const auto guided = paint({ { 224, 96 }, { 224, 224 } });
    EXPECT_TRUE(differs(plain, guided, 224, 224));
    EXPECT_FALSE(differs(plain, guided, 32, 224));

    Sprite sprite;
    sprite.x = sprite.y = 160.0;
    SpriteActor enemy;
    enemy.spriteIndex = sprites.add(sprite);
    combat.actors.push_back(enemy);
    EXPECT_FALSE(differs(plain, paint({}), 160, 160));
    kit.mapShowsActors = true;
    EXPECT_TRUE(differs(plain, paint({}), 160, 160));
}

TEST_F(HudTests, TheMapShowsEnemiesOnlyWithTheRadar)
{
    Sprite sprite;
    sprite.x = sprite.y = 160.0;
    SpriteActor enemy;
    enemy.spriteIndex = sprites.add(sprite);
    combat.actors.push_back(enemy);
    kit.mapUnlocked = true;
    draw();
    EXPECT_EQ(canvas.ellipses, 1);
    kit.mapShowsActors = true;
    draw();
    EXPECT_EQ(canvas.ellipses, 2);
    combat.actors.front().chasePlayer = false; // Not an enemy.
    draw();
    EXPECT_EQ(canvas.ellipses, 1);
    combat.actors.front().chasePlayer = true;
    combat.actors.front().dead = true;
    draw();
    EXPECT_EQ(canvas.ellipses, 1);
}

TEST_F(HudTests, ShowsTheLastTwoMessagesForFourSeconds)
{
    for (int index = 0; index < 10; ++index) {
        addEvent(events, "message " + std::to_string(index), 1000 + index);
    }
    EXPECT_EQ(events.size(), 8u);
    draw(2000);
    EXPECT_TRUE(canvas.shows("message 9"));
    EXPECT_TRUE(canvas.shows("message 8"));
    EXPECT_FALSE(canvas.shows("message 7"));
    draw(6000);
    EXPECT_FALSE(canvas.shows("message 9"));
}

TEST_F(HudTests, ALongMessageTakesMoreLinesAndMoreTime)
{
    std::string text = "first";
    for (int word = 0; word < 40; ++word) {
        text += " word" + std::to_string(word);
    }
    addEvent(events, text, 1000);
    draw(5500);
    EXPECT_FALSE(canvas.shows(text));
    bool begins = false, ends = false;
    for (const auto& line : canvas.texts) {
        begins = begins || line.starts_with("first");
        ends = ends || line.ends_with("word39");
    }
    EXPECT_TRUE(begins && ends);
    draw(60000);
    EXPECT_FALSE(canvas.shows("word39"));
}

TEST_F(HudTests, ShowsTheFlashlightOnceFound)
{
    draw();
    EXPECT_FALSE(canvas.shows("LIGHT OFF"));
    kit.flashlight = true;
    draw();
    EXPECT_TRUE(canvas.shows("LIGHT OFF"));
    kit.flashlightOn = true;
    draw();
    EXPECT_TRUE(canvas.shows("LIGHT ON"));
    map.setFlashlightBatterySeconds(60.0);
    kit.flashlightCharge = 0.415;
    draw();
    EXPECT_TRUE(canvas.shows("LIGHT ON 42%"));
}

TEST_F(HudTests, CountsTheKeysThatDoNotFit)
{
    for (int index = 0; index < 8; ++index) {
        kit.addKey("key" + std::to_string(index));
    }
    draw();
    EXPECT_FALSE(canvas.shows("KEYS 8"));
    kit.addKey("one more");
    draw();
    EXPECT_TRUE(canvas.shows("KEYS 9"));
}

TEST_F(HudTests, LiftButtonsFollowTheFloors)
{
    lifts.load(nlohmann::json::parse(R"({
        "layers": [ { "id": "a", "name": "Hall" }, { "id": "b", "name": "Vault" }, { "id": "c", "name": "Roof" } ],
        "layerTransitions": [
            { "fromLayer": "a", "toLayer": "b", "requiredKey": "blue", "trigger": { "blockId": "0", "row": 1, "column": 1 } } ] })"));
    EXPECT_TRUE(drawLiftPanel(canvas, canvas.viewport, lifts, kit, layer).empty()) << "Outside the lift.";
    for (int step = 0; step < 100 && !lifts.panel().visible; ++step) {
        lifts.update(layer, player, map, 0.05);
    }
    ASSERT_TRUE(lifts.panel().visible);
    const auto buttons = drawLiftPanel(canvas, canvas.viewport, lifts, kit, layer);
    ASSERT_EQ(buttons.size(), 3u);
    EXPECT_EQ(buttons[1].second, 1u);
    EXPECT_TRUE(buttons[1].first.contains({ buttons[1].first.left, buttons[1].first.top }));
    EXPECT_FALSE(buttons[0].first.contains({ buttons[1].first.left, buttons[1].first.top }));
    EXPECT_TRUE(canvas.shows("1. Hall  [Current floor]"));
    EXPECT_TRUE(canvas.shows("2. Vault  [blue key]"));
    EXPECT_TRUE(canvas.shows("3. Roof  [No direct route]"));
}

TEST_F(HudTests, FindsPortraitsAndKeyImages)
{
    std::set<std::string> files;
    for (const auto* name : { "100", "80", "60", "40", "20", "5", "0" }) {
        files.insert("world/hud/player_status/status_" + std::string(name) + ".png");
    }
    files.insert("world/sprites/items/item_red_key/128/front.png");
    std::map<std::string, const Texture*> loaded;
    const auto load = [&](const std::string& file) -> std::shared_ptr<Texture> {
        if (!files.contains(file)) {
            return nullptr;
        }
        auto image = std::make_shared<Texture>(1, 1);
        loaded[file] = image.get();
        return image;
    };
    HudImages images;
    EXPECT_EQ(images.portrait(1.0), nullptr);
    images.loadPortraits("world/", load);
    EXPECT_EQ(images.portrait(1.0), loaded.at("world/hud/player_status/status_100.png"));
    EXPECT_EQ(images.portrait(0.9), loaded.at("world/hud/player_status/status_80.png"));
    EXPECT_EQ(images.portrait(0.05), loaded.at("world/hud/player_status/status_5.png"));
    EXPECT_EQ(images.portrait(0.0), loaded.at("world/hud/player_status/status_0.png"));
    const auto* key = images.key("Red", "world/", load);
    EXPECT_EQ(key, loaded.at("world/sprites/items/item_red_key/128/front.png"));
    EXPECT_EQ(images.key("blue", "world/", load), nullptr);

    files.erase("world/hud/player_status/status_40.png");
    images.loadPortraits("world/", load);
    EXPECT_EQ(images.portrait(1.0), nullptr) << "An incomplete set is not used.";
}
