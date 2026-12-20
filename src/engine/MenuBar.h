// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct MenuItem {
    std::string text; // Empty for a line between groups.
    std::string shortcut; // Only shown. The player handles the key.
    std::function<void()> run;
    bool checked = false;
    bool enabled = true;
};

struct Menu {
    std::string title;
    std::vector<MenuItem> items;
};

// A menu bar drawn by the player, for systems without native menus.
class MenuBar {
public:
    static constexpr int height = 26;
    enum class Key { Left, Right, Up, Down, Enter, Escape };

    // Call it before every frame, so that the marks follow the game.
    void update(std::vector<Menu> menus);

    bool isOpen() const noexcept { return m_open.has_value(); }
    void open() noexcept; // The first menu.
    bool open(char initial) noexcept; // The first menu whose title starts with this letter.
    void close() noexcept;

    // Enter runs the selected item.
    void press(Key key);
    // The mouse acts on the last frame drawn.
    void pointAt(HudPoint point) noexcept;
    // Opens a menu or runs an item. Returns false when the click is not for the menus.
    bool click(HudPoint point);

    // The bar covers the top of the view.
    void draw(HudCanvas& canvas, const HudRect& view);

private:
    using Areas = std::vector<std::pair<HudRect, std::size_t>>;
    static std::optional<std::size_t> find(const Areas& areas, HudPoint point) noexcept;

    void show(std::size_t menu) noexcept;
    bool selectable(std::size_t item) const noexcept;
    void moveSelection(int direction) noexcept;
    void run(std::size_t item);
    void drawItems(HudCanvas& canvas, const HudRect& view, int left);

    std::vector<Menu> m_menus;
    std::optional<std::size_t> m_open;
    std::optional<std::size_t> m_selected;
    Areas m_titleAreas;
    Areas m_itemAreas;
    HudRect m_panel;
};
