#include "Arsenal.h"
#include "Cheats.h"
#include "MenuBar.h"
#include "Pickups.h"
#include "PlayerLife.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr HudRect kView{ 0, 0, 800, 600 };

// Remembers where every text goes and checks that nothing leaves the view.
class MenuCanvas final : public HudCanvas {
public:
    explicit MenuCanvas(const HudRect& view) : m_view(view) {}

    void fill(const HudRect& area, HudColor) override { inside(area); }
    void frame(const HudRect& area, HudPen) override { inside(area); }
    void ellipse(const HudRect& area, std::optional<HudColor>, HudPen) override { inside(area), ++marks; }
    void polygon(const std::vector<HudPoint>&, std::optional<HudColor>, HudPen) override {}
    void line(const std::vector<HudPoint>&, HudPen) override {}
    int measure(const std::string& text, HudFont) override { return static_cast<int>(text.size()) * 8; }
    void write(int, int, const std::string&, HudColor, HudFont) override {}
    void writeIn(const HudRect& area, const std::string& text, HudColor, HudFont) override
    {
        inside(area);
        texts[text] = { (area.left + area.right) / 2, (area.top + area.bottom) / 2 };
    }
    void picture(const Texture&, const HudRect&) override {}
    void icon(const Texture&, const HudRect&, HudColor) override {}
    void beginClip(const HudRect&) override {}
    void endClip() override {}

    std::map<std::string, HudPoint> texts; // By their middle.
    int marks = 0;

private:
    void inside(const HudRect& area) const
    {
        EXPECT_GE(area.left, m_view.left);
        EXPECT_GE(area.top, m_view.top);
        EXPECT_LE(area.right, m_view.right);
        EXPECT_LE(area.bottom, m_view.bottom);
    }

    HudRect m_view;
};

class MenuBarTests : public testing::Test {
protected:
    void SetUp() override
    {
        bar.update({
            { "File", { { "Open", "", run("open") }, {}, { "Broken", "", run("broken"), false, false },
                { "Exit", "F12", run("exit") } } },
            { "View", { { "Fullscreen", "F5", run("fullscreen"), true } } }
        });
    }

    std::function<void()> run(std::string name)
    {
        return [this, name] { ran.push_back(name); };
    }

    MenuCanvas draw(const HudRect& view = kView)
    {
        MenuCanvas canvas(view);
        bar.draw(canvas, view);
        return canvas;
    }

    MenuBar bar;
    std::vector<std::string> ran;
};

TEST_F(MenuBarTests, TheMouseOpensAMenuAndRunsAnItem)
{
    EXPECT_FALSE(draw().texts.contains("Open"));
    ASSERT_TRUE(bar.click(draw().texts.at("File")));
    ASSERT_TRUE(bar.isOpen());
    EXPECT_TRUE(bar.click(draw().texts.at("Exit")));
    EXPECT_EQ(std::vector<std::string>{ "exit" }, ran);
    EXPECT_FALSE(bar.isOpen());
}

TEST_F(MenuBarTests, MovingOverAnotherTitleChangesMenuOnlyWhileOneIsOpen)
{
    const auto view = draw().texts.at("View");
    bar.pointAt(view);
    EXPECT_FALSE(bar.isOpen());
    bar.open();
    bar.pointAt(view);
    const auto canvas = draw();
    EXPECT_TRUE(canvas.texts.contains("Fullscreen"));
    EXPECT_FALSE(canvas.texts.contains("Open"));
    EXPECT_EQ(1, canvas.marks);
}

TEST_F(MenuBarTests, AClickElsewhereClosesTheMenuAndReachesTheGameOnlyWhenNoneIsOpen)
{
    draw();
    EXPECT_FALSE(bar.click({ 400, 400 }));
    bar.open();
    draw();
    EXPECT_TRUE(bar.click({ 400, 400 }));
    EXPECT_FALSE(bar.isOpen());
    EXPECT_TRUE(ran.empty());
}

TEST_F(MenuBarTests, DisabledItemsDoNotRun)
{
    bar.open();
    EXPECT_TRUE(bar.click(draw().texts.at("Broken")));
    EXPECT_TRUE(bar.isOpen());
    EXPECT_TRUE(ran.empty());
}

TEST_F(MenuBarTests, TheArrowsSkipLinesAndDisabledItems)
{
    bar.open();
    bar.press(MenuBar::Key::Down);
    bar.press(MenuBar::Key::Down);
    bar.press(MenuBar::Key::Enter);
    bar.open();
    bar.press(MenuBar::Key::Up);
    bar.press(MenuBar::Key::Down); // Around to the first.
    bar.press(MenuBar::Key::Enter);
    EXPECT_EQ((std::vector<std::string>{ "exit", "open" }), ran);
}

TEST_F(MenuBarTests, TheKeyboardChangesMenuAndLeaves)
{
    EXPECT_FALSE(bar.open('x'));
    ASSERT_TRUE(bar.open('v'));
    EXPECT_TRUE(draw().texts.contains("Fullscreen"));
    bar.press(MenuBar::Key::Right);
    EXPECT_TRUE(draw().texts.contains("Open"));
    bar.press(MenuBar::Key::Left);
    EXPECT_TRUE(draw().texts.contains("Fullscreen"));
    bar.press(MenuBar::Key::Enter); // Nothing is selected yet.
    EXPECT_TRUE(ran.empty());
    bar.press(MenuBar::Key::Escape);
    EXPECT_FALSE(bar.isOpen());
}

TEST_F(MenuBarTests, AnActionMayReplaceTheMenus)
{
    bar.update({ { "File", { { "Swap", "", [this] { bar.update({}); ran.push_back("swap"); } } } } });
    bar.open();
    bar.press(MenuBar::Key::Down);
    bar.press(MenuBar::Key::Enter);
    EXPECT_EQ(std::vector<std::string>{ "swap" }, ran);
    draw();
}

TEST_F(MenuBarTests, ALongMenuFollowsTheSelectionInASmallWindow)
{
    Menu levels{ "Level", {} };
    for (int level = 0; level < 40; ++level) {
        levels.items.push_back({ "Level " + std::to_string(level), "", run(std::to_string(level)) });
    }
    bar.update({ levels });
    bar.open();
    bar.press(MenuBar::Key::Up);
    const HudRect small{ 0, 0, 200, 150 };
    const auto canvas = draw(small);
    ASSERT_TRUE(canvas.texts.contains("Level 39"));
    EXPECT_FALSE(canvas.texts.contains("Level 0"));
    EXPECT_TRUE(bar.click(canvas.texts.at("Level 38")));
    EXPECT_EQ(std::vector<std::string>{ "38" }, ran);
    bar.open();
    draw({ 0, 0, 30, 10 }); // Must not draw outside.
}

TEST(CheatsTests, GiveEverythingOnceAndReportIt)
{
    PlayerKit kit;
    EXPECT_STREQ("All keys enabled", giveAllKeys(kit));
    EXPECT_EQ(4u, kit.keys.size());
    EXPECT_STREQ("All keys already enabled", giveAllKeys(kit));

    PlayerLife life;
    life.stats.maxHealth = 100.0;
    life.stats.health = 40.0;
    EXPECT_STREQ("Energy restored", refillEnergy(life));
    EXPECT_DOUBLE_EQ(100.0, life.stats.health);
    EXPECT_STREQ("Energy already full", refillEnergy(life));

    Arsenal empty;
    EXPECT_STREQ("No ammo-based weapon available", refillAmmo(empty));
    EXPECT_STREQ("All weapons already available", giveAllWeapons(empty));
}

} // namespace
