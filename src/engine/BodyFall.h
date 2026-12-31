// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <optional>
#include <utility>

struct Sprite;
class WorldMap;

// On a level with raised floors, a body that would lie across a parapet or an edge goes over it and drops
// to the ground below. One that would lie inside a wall ends up beside it.
struct BodyFall {
    std::pair<double, double> from;
    std::pair<double, double> to;
    double fromHeight = 0.0;
    double toHeight = 0.0;
    double lift = 0.0; // Speed upwards at the start, to clear the parapet.
    double gravity = 0.0;
    double duration = 0.0;
    double seconds = 0.0;

    // Where the body goes, or nothing when it can lie where it is.
    static std::optional<BodyFall> plan(const WorldMap& map, const Sprite& sprite);

    // False once it has landed.
    bool advance(const WorldMap& map, Sprite& sprite, double deltaSeconds);
};
