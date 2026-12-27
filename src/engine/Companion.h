// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Combat.h"
#include "Guide.h"
#include "SceneLoader.h"
#include "WorldMap.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The captive that the player sets free. From then on they follow the player to every level.
// The level of the cell holds a sprite named "mission_captive", the others one named "mission_companion".
class Companion {
public:
    explicit Companion(std::function<void(const std::string& message)> say);

    static bool isCompanion(const SceneLoader::SpriteInstance& instance) noexcept;

    // Invalid on levels without them. The sprite is where the level places it.
    void enterLevel(SpriteCollection& sprites, std::size_t spriteIndex = kInvalidSpriteIndex);
    // The player has moved to another place, or the ledger has changed.
    void rejoin() noexcept { m_placed = false; }

    // Only after the rescue.
    std::optional<WorldMap::Point2d> position(const SpriteCollection& sprites) const;
    bool boarding() const noexcept { return m_boarding; } // The lift should wait a moment.
    bool talking() const noexcept { return m_talkSeconds > 0.0; }

    // Call it at every simulation step while the player is alive. Marks the rescue in the ledger.
    void update(const GuideScene& scene, SpriteLedger& ledger, double seconds);

private:
    using Point = WorldMap::Point2d;

    bool place(const GuideScene& scene, Sprite& body) const;
    std::optional<Point> cabin(const GuideScene& scene) const; // Of the lift where the player stands.
    std::optional<Point> seat(const GuideScene& scene, const Sprite& body, Point cabin) const;
    void follow(const GuideScene& scene, Sprite& body, double seconds);

    std::function<void(const std::string&)> m_say;
    std::size_t m_index = kInvalidSpriteIndex;
    Point m_home{}; // The place in the cell.
    double m_homeFacing = 0.0;
    std::vector<Point> m_trail; // Where the player has walked, oldest first.
    double m_speed = 0.0;
    double m_stuckSeconds = 0.0;
    double m_talkSeconds = 0.0;
    bool m_placed = false;
    bool m_free = false;
    bool m_boarding = false;
    bool m_walking = false;
};
