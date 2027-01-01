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

// Shots that take time to arrive, and the marks that all the weapons leave on the level.
// Points are x, height and y in world units, as in the renderer.
class Plasma {
public:
    using Point = std::array<double, 3>;

    static constexpr Point kGreen{ 0.16, 1.0, 0.42 };

    static constexpr double kBurstSeconds = 0.35;
    static constexpr double kBlastSeconds = 0.9; // Of the fire.
    static constexpr double kBlastSmokeSeconds = 3.4; // Until its smoke is gone.
    static constexpr double kPuffSeconds = 1.3;

    struct Bolt {
        Point at{};
        Point velocity{}; // World units per second.
        double damage = 0.0;
        double remaining = 0.0; // World units left before it fades.
        std::optional<std::size_t> shooter; // The sprite of an enemy. Empty for the player.
        double blastCells = 0.0; // Radius of the explosion of a missile. Zero for plasma.
        double smokeSeconds = 0.0; // Until the next puff of its trail.
        Point color = kGreen; // Red, green and blue of the plasma.

        bool missile() const noexcept { return blastCells > 0.0; }
    };

    enum class Stain { Plasma, Bullet, Soot, Crack };

    // A rectangle on a surface. The four reaches are shorter where the surface ends.
    struct Mark {
        Stain stain = Stain::Plasma;
        Point at{};
        Point normal{};
        Point side{};
        Point up{};
        std::array<double, 4> reach{}; // Toward -side, +side, -up and +up.
        double radius = 0.0;
        double age = 0.0;
        std::optional<std::pair<int, int>> door; // Row and column of the closed door it lies on.
        std::optional<std::size_t> leaf; // The model of the door leaf it lies on, and turns with.
        double leafDegrees = 0.0; // How far that leaf was turned when the mark was last moved.
        Point color = kGreen; // Of the embers that plasma leaves.
    };

    struct Burst {
        Point at{};
        double age = 0.0;
        double blast = 0.0; // Radius of the explosion of a missile in world units. Zero for plasma.
        Point color = kGreen;
        double smokeSeconds = kBlastSmokeSeconds;

        double seconds() const noexcept { return blast > 0.0 ? smokeSeconds : kBurstSeconds; }
    };

    // Smoke behind a missile, or dust where a bullet hits.
    struct Puff {
        Point at{};
        double age = 0.0;
        double size = 1.0;
        double seconds = kPuffSeconds; // How long it lasts.
    };

    // A piece of a broken window. It falls, and lies on the floor for a while.
    struct Shard {
        Point at{};
        Point velocity{}; // World units per second.
        double size = 0.0;
        double angle = 0.0;
        double spin = 0.0; // Radians per second.
        double age = 0.0;
        bool lying = false;
    };

    struct Impact {
        double share = 1.0; // How far along the step.
        bool outside = false; // The shot leaves the level.
        std::optional<Mark> mark;
        std::optional<std::pair<int, int>> glass; // Row and column of the pane it hits.
    };

    static constexpr std::size_t kMaxMarks = 160; // The oldest go first.
    static constexpr std::size_t kMaxShards = 160;
    static constexpr double kShardSeconds = 9.0;
    static constexpr double kMarkRadiusCells = 0.15;
    static constexpr double kBulletRadiusCells = 0.032;
    static constexpr double kCrackRadiusCells = 0.17;

    std::vector<Bolt> bolts;
    std::vector<Mark> marks;
    std::vector<Burst> bursts;
    std::vector<Puff> smoke;
    std::vector<Shard> shards;

    void clear();

    // Cools the burns and ends the bursts. Marks turn with the leaves of hinged doors.
    // Those of doors that slide away and of broken glass are forgotten.
    void advance(const WorldMap& map, double deltaSeconds);

    // The first wall, floor, ceiling or piece of furniture on the way.
    std::optional<Impact> trace(const WorldMap& map, const Point& from, const Point& to,
        double markRadiusCells = kMarkRadiusCells);
    // Whether nothing solid stands between two points. Objects count with their real shape, not with the box around them.
    bool clearView(const WorldMap& map, const Point& from, const Point& to);

    void burst(const Point& at, double blast = 0.0, const Point& color = kGreen) { bursts.push_back({ at, 0.0, blast, color }); }
    void burn(Mark mark);

private:
    double reachOf(const WorldModelMesh& mesh);

    std::unordered_map<const WorldModelMesh*, double> m_reach; // Horizontal size of each model, for a height of one.
};

// Rise of the middle of the picture for each unit ahead of the player.
double viewClimb(const Player& player, const WorldMap& map) noexcept;
double viewSlope(double climb, const WorldMap& map) noexcept; // The other way round.
