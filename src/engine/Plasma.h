// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

class Player;
class WorldMap;
struct WorldModelMesh;

// Shots that take time to arrive, and the burns they leave where they hit the level.
// Points are x, height and y in world units, as in the renderer.
class Plasma {
public:
    using Point = std::array<double, 3>;

    struct Bolt {
        Point at{};
        Point velocity{}; // World units per second.
        double damage = 0.0;
        double remaining = 0.0; // World units left before it fades.
        std::optional<std::size_t> shooter; // The sprite of an enemy. Empty for the player.
    };

    // A rectangle on a surface. The four reaches are shorter where the surface ends.
    struct Mark {
        Point at{};
        Point normal{};
        Point side{};
        Point up{};
        std::array<double, 4> reach{}; // Toward -side, +side, -up and +up.
        double radius = 0.0;
        double age = 0.0;
        std::optional<std::pair<int, int>> door; // Row and column of the closed door it lies on.
    };

    struct Burst {
        Point at{};
        double age = 0.0;
    };

    struct Impact {
        double share = 1.0; // How far along the step.
        bool outside = false; // The shot leaves the level.
        std::optional<Mark> mark;
    };

    static constexpr std::size_t kMaxMarks = 64;
    static constexpr double kBurstSeconds = 0.35;
    static constexpr double kMarkRadiusCells = 0.15;

    std::vector<Bolt> bolts;
    std::vector<Mark> marks;
    std::vector<Burst> bursts;

    void clear();

    // Cools the burns, ends the bursts and forgets the burns of a door that opens.
    void advance(const WorldMap& map, double deltaSeconds);

    // The first wall, floor, ceiling or piece of furniture on the way.
    std::optional<Impact> trace(const WorldMap& map, const Point& from, const Point& to);

    void burst(const Point& at) { bursts.push_back({ at, 0.0 }); }
    void burn(Mark mark);

private:
    std::unordered_map<const WorldModelMesh*, double> m_reach; // Horizontal size of each model, for a height of one.
};

// Rise of the middle of the picture for each unit ahead of the player.
double viewClimb(const Player& player, const WorldMap& map) noexcept;
