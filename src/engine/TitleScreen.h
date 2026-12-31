// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Difficulty.h"
#include "HudCanvas.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct GameInfo;

// The menu of a finished game, before and between the games. The player program carries out what it asks for.
class TitleScreen {
public:
    enum class Key { Up, Down, Enter, Escape };
    enum class Action { None, Continue, NewGame, Language, Fullscreen, Music, Effects, Quit };

    struct Options {
        bool fullscreen = false;
        bool music = true;
        bool effects = true;
    };

    bool isOpen() const noexcept { return m_open; }
    // The label of the saved game is empty when there is none.
    void open(const GameInfo& game, std::shared_ptr<Texture> background, std::string savedGame,
        std::shared_ptr<Texture> logo = nullptr);
    void close() noexcept { m_open = false; }
    void failed(std::string reason) { m_error = std::move(reason); }

    Action press(Key key);
    void pointAt(HudPoint point);
    Action click(HudPoint point);

    Difficulty difficulty() const noexcept { return m_difficulty; } // For a new game.

    void draw(HudCanvas& canvas, const HudRect& area, const Options& options);

private:
    enum class Page { Main, Difficulty, Options };
    struct Item {
        std::string text;
        std::string hint;
        Action action = Action::None;
        Page page = Page::Main; // Where it leads when it has no action.
        std::string value; // Of a setting.
    };

    std::vector<Item> items(const Options& options) const;
    void show(Page page);
    void drawLogo(HudCanvas& canvas, const HudRect& area, int left);
    void drawBackground(HudCanvas& canvas, const HudRect& area) const;

    bool m_open = false;
    Page m_page = Page::Main;
    std::size_t m_selected = 0;
    Difficulty m_difficulty = Difficulty::Commander;
    std::string m_title;
    std::string m_subtitle;
    std::string m_saved;
    std::string m_error;
    std::shared_ptr<Texture> m_background;
    std::shared_ptr<Texture> m_logo;
    Texture m_logoPicture; // In the size of the last picture.
    HudRect m_logoArea;
    std::vector<HudRect> m_places; // Of the items in the last picture.
};
