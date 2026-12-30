// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "PauseMenu.h"

#include <algorithm>
#include <utility>

void PauseMenu::open(std::string savedGame, bool hasTitle)
{
    *this = {};
    m_open = true;
    m_hasTitle = hasTitle;
    m_saved = std::move(savedGame);
}

PauseMenu::Action PauseMenu::press(Key key)
{
    if (!m_open) {
        return Action::None;
    }
    const auto asked = std::exchange(m_asked, std::nullopt);
    m_message.clear();
    m_error = false;
    switch (key) {
    case Key::Escape:
        if (asked) {
            return Action::None;
        }
        [[fallthrough]];
    case Key::Pause:
    case Key::Enter:
        close();
        return Action::None;
    case Key::Save:
        return Action::Save;
    case Key::Load:
        if (m_saved.empty()) {
            failed("There is no saved game yet.");
            return Action::None;
        }
        if (asked == key || m_upToDate) {
            return Action::Load;
        }
        m_asked = key;
        m_message = "Unsaved progress will be lost. Press L again to load.";
        return Action::None;
    case Key::Title:
        if (!m_hasTitle) {
            return Action::None;
        }
        if (asked == key || m_upToDate) {
            return Action::Title;
        }
        m_asked = key;
        m_message = "Unsaved progress will be lost. Press Q again to leave.";
        return Action::None;
    }
    return Action::None;
}

void PauseMenu::saved(std::string savedGame)
{
    m_saved = std::move(savedGame);
    m_upToDate = true;
    m_message = "Game saved.";
}

void PauseMenu::failed(std::string reason)
{
    m_message = std::move(reason);
    m_error = true;
}

void PauseMenu::draw(HudCanvas& canvas, const HudRect& viewport) const
{
    if (!m_open || viewport.width() < 240 || viewport.height() < 180) {
        return;
    }
    constexpr int margin = 24;
    const auto width = std::min(560, viewport.width() - 32);
    const int height = m_hasTitle ? 262 : 236;
    const auto left = viewport.left + (viewport.width() - width) / 2;
    const auto top = viewport.top + (viewport.height() - height) / 2;
    const HudRect panel{ left, top, left + width, top + height };
    canvas.fill(panel, hudRgb(12, 18, 24));
    canvas.frame(panel, { hudRgb(70, 170, 190), 2 });
    canvas.text(left + margin, top + 16, "GAME PAUSED", hudRgb(120, 225, 240), HudFont::Large);

    auto y = top + 54;
    const auto line = [&](const std::string& text, HudColor color, int step) {
        canvas.textIn({ left + margin, y, panel.right - margin, y + 22 }, text, color, HudFont::Small);
        y += step;
    };
    constexpr auto text = hudRgb(225, 232, 238);
    constexpr auto hint = hudRgb(150, 160, 172);
    line("P   Continue", text, 26);
    line("S   Save the game", text, 26);
    line("L   Load the saved game", m_saved.empty() ? hint : text, m_hasTitle ? 26 : 34);
    if (m_hasTitle) {
        line("Q   Quit to the title screen", text, 34);
    }
    line(m_saved.empty() ? "No saved game" : "Saved: " + m_saved, hint, 34);
    if (!m_message.empty()) {
        line(m_message, m_error ? hudRgb(240, 120, 110) : m_asked ? hudRgb(255, 220, 88) : hudRgb(150, 230, 150), 0);
    }
}
