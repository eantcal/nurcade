// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <string>

// The panel of a paused game. The player program saves and loads.
class PauseMenu {
public:
    enum class Key { Pause, Save, Load, Enter, Escape };
    enum class Action { None, Save, Load };

    bool isOpen() const noexcept { return m_open; }
    void open(std::string savedGame); // Its label, or empty when there is none.
    void close() noexcept { m_open = false; }

    // Loading drops the game in progress, so it has to be asked twice, unless it has just been saved.
    Action press(Key key);

    void saved(std::string savedGame);
    void failed(std::string reason);

    void draw(HudCanvas& canvas, const HudRect& viewport) const; // Nothing while closed.

private:
    bool m_open = false;
    bool m_confirming = false;
    bool m_upToDate = false; // The game has not moved on since it was saved.
    bool m_error = false;
    std::string m_saved;
    std::string m_message;
};
