// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "WorldMap.h"

#include <cstddef>
#include <optional>
#include <string>

// The player's steps, whose sound depends on the ground.
class Footsteps {
public:
    struct Step {
        std::string file; // In the folder effects/footsteps of a world.
        int volumePercent = 100;
    };

    // Returns the step that falls between the two positions, if any.
    std::optional<Step> advance(const WorldMap& map, WorldMap::Point2d from, WorldMap::Point2d to, bool running);
    void reset() noexcept { *this = {}; }

private:
    double m_distance = 0.42; // Cells since the last step. The first one comes early.
    std::size_t m_variant = 0;
};
