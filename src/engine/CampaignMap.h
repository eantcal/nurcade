// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "GameInfo.h"
#include "HudCanvas.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

// The map between the missions of a finished game. A bullet strikes the mission just completed,
// and a line runs to the next one.
class CampaignMap {
public:
    enum class Event { None, Shot };

    bool isOpen() const noexcept { return m_open; }
    // How many missions are behind the player, with the one that has just ended. None before the first.
    void open(const GameInfo& game, std::shared_ptr<Texture> picture, std::size_t completed);
    void close() noexcept { m_open = false; }

    Event advance(double seconds);
    // The player wants to go on. The first time during the scene only takes it to its end. True when the map may close.
    bool press() noexcept;

    void draw(HudCanvas& canvas, const HudRect& area) const;

private:
    bool finished() const noexcept;

    bool m_open = false;
    bool m_shot = false;
    double m_time = 0.0;
    std::size_t m_completed = 0;
    std::string m_title;
    std::vector<GameInfo::Place> m_places;
    std::shared_ptr<Texture> m_picture;
};

// The missions that come before this world. Empty when the game has no map, or the world is not on it.
std::optional<std::size_t> missionsBefore(const GameInfo& game, const std::filesystem::path& world);
