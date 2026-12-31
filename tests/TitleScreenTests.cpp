#include "GameInfo.h"
#include "Language.h"
#include "LogoPicture.h"
#include "TitleScreen.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Key = TitleScreen::Key;
using Action = TitleScreen::Action;

class TextCanvas final : public HudCanvas {
public:
    struct Text {
        HudPoint at;
        std::string words;
    };

    void fill(const HudRect&, HudColor) override {}
    void frame(const HudRect&, HudPen) override {}
    void ellipse(const HudRect&, std::optional<HudColor>, HudPen) override {}
    void polygon(const std::vector<HudPoint>&, std::optional<HudColor>, HudPen) override {}
    void line(const std::vector<HudPoint>&, HudPen) override {}
    int measure(const std::string& text, HudFont) override { return static_cast<int>(text.size()) * 12; }
    void write(int x, int y, const std::string& text, HudColor, HudFont) override { texts.push_back({ { x, y }, text }); }
    void writeIn(const HudRect& area, const std::string& text, HudColor, HudFont) override
    {
        texts.push_back({ { area.left, area.top }, text });
    }
    void picture(const Texture&, const HudRect& area) override { pictures.push_back(area); }
    void icon(const Texture&, const HudRect&, HudColor) override {}
    void beginClip(const HudRect&) override {}
    void endClip() override {}

    const Text* find(const std::string& words) const
    {
        const auto text = std::find_if(texts.begin(), texts.end(), [&](const Text& one) { return one.words == words; });
        return text == texts.end() ? nullptr : &*text;
    }

    std::vector<Text> texts;
    std::vector<HudRect> pictures;
};

struct TitleScreenTests : ::testing::Test {
    TextCanvas draw(TitleScreen::Options options = {})
    {
        TextCanvas canvas;
        title.draw(canvas, { 0, 0, 1280, 720 }, options);
        return canvas;
    }

    // The words of an item are inside its place.
    Action click(const std::string& words)
    {
        const auto canvas = draw();
        const auto* text = canvas.find(words);
        return text ? title.click({ text->at.x + 5, text->at.y + 5 }) : Action::None;
    }

    const GameInfo info{ .title = "A game", .subtitle = "Its story" };
    TitleScreen title;
};

struct GameInfoTests : ::testing::Test {
    GameInfoTests() { std::filesystem::create_directories(directory / "worlds"); }
    ~GameInfoTests() override { std::filesystem::remove_all(directory); }

    GameInfo read(const std::string& text) const
    {
        std::ofstream(directory / "game.json") << text;
        return readGameInfo(directory / "game.json");
    }

    const std::filesystem::path directory = std::filesystem::path(::testing::TempDir())
        / (std::string("nurcade-") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
};

} // namespace

TEST_F(TitleScreenTests, StartsANewGameWithTheChosenDifficulty)
{
    EXPECT_EQ(title.press(Key::Enter), Action::None) << "Closed.";
    title.open(info, nullptr, {});
    EXPECT_TRUE(draw().find("A game"));
    EXPECT_FALSE(draw().find("Continue")) << "There is no saved game.";
    EXPECT_EQ(title.press(Key::Enter), Action::None);
    EXPECT_TRUE(draw().find("No Way Back"));
    title.press(Key::Down); // From Commander.
    EXPECT_EQ(title.press(Key::Enter), Action::NewGame);
    EXPECT_EQ(title.difficulty(), Difficulty::Veteran);
    EXPECT_TRUE(title.isOpen()) << "The player program closes it when the game has loaded.";
}

TEST_F(TitleScreenTests, ALogoTakesThePlaceOfTheTitle)
{
    title.open(info, nullptr, {}, std::make_shared<Texture>(400, 160));
    auto canvas = draw();
    EXPECT_FALSE(canvas.find("A game"));
    ASSERT_EQ(canvas.pictures.size(), 1u);
    const auto place = canvas.pictures.front();
    EXPECT_NEAR(static_cast<double>(place.width()) / place.height(), 2.5, .02) << "Its own proportions.";
    EXPECT_LT(place.bottom, canvas.find("Its story")->at.y);
    title.press(Key::Enter); // The longest page.
    canvas = draw();
    EXPECT_EQ(canvas.pictures.front().right, place.right) << "It does not move.";
    EXPECT_LT(place.bottom, canvas.find("Choose the difficulty")->at.y);
}

TEST(LogoPictureTests, ClearPixelsLeaveNoColorBehind)
{
    Texture image(4, 2);
    image.setHasAlpha(true);
    for (std::uint32_t y = 0; y < 2; ++y) {
        for (std::uint32_t x = 0; x < 4; ++x) {
            image.setPixel(x, y, x < 2 ? 0x00ff0000u : 0xff204060u); // Clear red, then solid blue.
        }
    }
    const auto small = logoPicture(image, 2, 1, [](int) { return hudRgb(1, 2, 3); });
    EXPECT_EQ(small.getPixel(0, 0), 0xff010203u);
    EXPECT_EQ(small.getPixel(1, 0), 0xff204060u);
    const auto large = logoPicture(image, 8, 4, [](int row) { return hudRgb(row, 0, 0); });
    EXPECT_EQ(large.getPixel(0, 3), 0xff030000u);
    EXPECT_EQ(large.getPixel(7, 3), 0xff204060u);
}

TEST_F(TitleScreenTests, OffersTheSavedGameFirst)
{
    title.open(info, nullptr, "Roof, today");
    EXPECT_TRUE(draw().find("Roof, today"));
    EXPECT_EQ(title.press(Key::Enter), Action::Continue);
    title.failed("It cannot be read.");
    EXPECT_TRUE(draw().find("It cannot be read."));
    title.press(Key::Up);
    EXPECT_EQ(title.press(Key::Enter), Action::Quit);
}

TEST_F(TitleScreenTests, TheMouseWorksOnEveryPage)
{
    title.open(info, nullptr, {});
    EXPECT_EQ(title.click({ 1270, 10 }), Action::None);
    EXPECT_EQ(click("Options"), Action::None);
    EXPECT_EQ(click("Fullscreen"), Action::Fullscreen);
    EXPECT_EQ(click("Background music"), Action::Music);
    EXPECT_EQ(click("Sound effects"), Action::Effects);
    EXPECT_FALSE(draw().find("Language")) << "There is only one.";
    const auto folder = std::filesystem::temp_directory_path() / "nurcade-title-language";
    std::filesystem::create_directories(folder / "languages");
    std::ofstream(folder / "languages" / "it.json") << R"({ "Church": "Chiesa" })";
    loadWorldTexts(folder);
    EXPECT_EQ(click("Language"), Action::Language);
    loadWorldTexts({});
    std::filesystem::remove_all(folder);
    EXPECT_TRUE(draw({ .music = true, .effects = false }).find("Off"));
    EXPECT_EQ(click("Back"), Action::None);
    EXPECT_EQ(click("Quit"), Action::Quit);
    click("New game");
    EXPECT_EQ(click("Tourist"), Action::NewGame);
    EXPECT_EQ(title.difficulty(), Difficulty::Tourist);
    title.press(Key::Escape);
    EXPECT_TRUE(draw().find("New game"));
}

TEST_F(GameInfoTests, FindsTheFilesNextToIt)
{
    std::ofstream(directory / "worlds" / "one.world.json") << "{}";
    const auto game = read(R"({ "title": "A game", "subtitle": "Its story", "saves": "AGame",
        "firstWorld": "worlds/one.world.json", "background": "title.png", "logo": "logo.png" })");
    EXPECT_EQ(game.logo.filename(), "logo.png");
    EXPECT_EQ(game.title, "A game");
    EXPECT_EQ(game.saves, "AGame");
    EXPECT_TRUE(std::filesystem::equivalent(game.firstWorld, directory / "worlds" / "one.world.json"));
    EXPECT_EQ(game.background.filename(), "title.png");
    EXPECT_TRUE(isGameFile(directory / "game.json"));
    EXPECT_FALSE(isGameFile(directory / "one.world.json"));
}

TEST_F(GameInfoTests, BringsItsOwnFonts)
{
    std::ofstream(directory / "one.json") << "{}";
    std::ofstream(directory / "Letters.ttf") << "font";
    const std::string start = R"({ "title": "A", "saves": "A", "firstWorld": "one.json", "fonts": )";
    useFonts(read(start + R"({ "text": "Letters.ttf" } })"));
    EXPECT_EQ(hudFontFiles()[static_cast<std::size_t>(HudFont::Small)].filename(), "Letters.ttf");
    EXPECT_EQ(hudFontFiles()[static_cast<std::size_t>(HudFont::Table)].filename(), "Letters.ttf") << "Without one for tables.";
    EXPECT_TRUE(hudFontFiles()[static_cast<std::size_t>(HudFont::Title)].empty());
    hudFontFiles() = {};
    EXPECT_THROW(read(start + R"({ "title": "missing.ttf" } })"), std::runtime_error);
}

TEST_F(GameInfoTests, RefusesFilesThatWouldNotPlay)
{
    std::ofstream(directory / "one.json") << "{}";
    for (const auto* text : { "", "[]", R"({ "saves": "A", "firstWorld": "one.json" })",
             R"({ "title": "A", "firstWorld": "one.json" })", R"({ "title": "A", "saves": "../A", "firstWorld": "one.json" })",
             R"({ "title": "A", "saves": "..", "firstWorld": "one.json" })", R"({ "title": "A", "saves": "A" })",
             R"({ "title": "A", "saves": "A", "firstWorld": "missing.json" })" }) {
        EXPECT_THROW(read(text), std::runtime_error) << text;
    }
}
