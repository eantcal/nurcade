#include "PauseMenu.h"

#include <gtest/gtest.h>

using Key = PauseMenu::Key;
using Action = PauseMenu::Action;

TEST(PauseMenuTests, ClosesWithTheKeysThatContinue)
{
    for (const auto key : { Key::Pause, Key::Enter, Key::Escape }) {
        PauseMenu menu;
        menu.open({});
        EXPECT_TRUE(menu.isOpen());
        EXPECT_EQ(menu.press(key), Action::None);
        EXPECT_FALSE(menu.isOpen());
    }
}

TEST(PauseMenuTests, AsksTwiceBeforeDroppingTheGame)
{
    PauseMenu menu;
    menu.open("Lobby");
    EXPECT_EQ(menu.press(Key::Load), Action::None);
    EXPECT_EQ(menu.press(Key::Escape), Action::None); // Only takes the question back.
    EXPECT_TRUE(menu.isOpen());
    EXPECT_EQ(menu.press(Key::Load), Action::None);
    EXPECT_EQ(menu.press(Key::Load), Action::Load);
}

TEST(PauseMenuTests, LoadsAtOnceAfterSaving)
{
    PauseMenu menu;
    menu.open({});
    EXPECT_EQ(menu.press(Key::Load), Action::None);
    EXPECT_EQ(menu.press(Key::Load), Action::None); // There is nothing to load.
    EXPECT_EQ(menu.press(Key::Save), Action::Save);
    menu.saved("Lobby");
    EXPECT_EQ(menu.press(Key::Load), Action::Load);
}

TEST(PauseMenuTests, LeavesForTheTitleScreenOnlyInAFinishedGame)
{
    PauseMenu menu;
    menu.open("Lobby");
    EXPECT_EQ(menu.press(Key::Title), Action::None);
    EXPECT_EQ(menu.press(Key::Title), Action::None);
    menu.open("Lobby", true);
    EXPECT_EQ(menu.press(Key::Load), Action::None);
    EXPECT_EQ(menu.press(Key::Title), Action::None) << "The first question was another one.";
    EXPECT_EQ(menu.press(Key::Title), Action::Title);
}
