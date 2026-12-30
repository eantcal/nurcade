// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

class WorldMap;
struct Sprite;

struct ActorScene;
struct SpriteActor;

// What a hostile actor knows and intends to do. Lengths are in cells unless noted.
struct ActorMind {
    using Point = std::pair<double, double>;

    bool enabled = false; // Combat gives a mind to the enemies that chase and hurt the player.
    double reactionSeconds = 0.35; // Between seeing the player and acting.
    double awareness = 0.0; // Grows while the player is in sight. At one the actor engages.
    bool engaged = false;
    bool returning = false; // On the way home after giving up.
    bool seesPlayer = false;
    bool laneClear = true; // No companion on the line of fire.
    bool takingCover = false;
    Point lastSeen{}; // World units.
    double secondsSinceSeen = 0.0;
    double searchSeconds = 0.0; // Spent looking around the last known position.
    double pauseSeconds = 0.0; // Short halt, such as the surprise of a warned companion.
    double hurtSeconds = 0.0; // Recently hit.
    double homeFacing = 0.0;

    Point goal{}; // World units.
    bool hasGoal = false;
    double decisionSeconds = 0.0; // Until the next choice of position.
    std::vector<Point> route; // Way around the obstacles, nearest point first.
    double routeSeconds = 0.0; // Until the next search for a route.
    Point velocity{}; // World units per second.
    double steerSign = 1.0; // Side from which the last obstacle was avoided.
    std::uint32_t random = 0;
};

namespace actorTactics {

// Makes the actor aware of a position, for example because of a shot.
void alert(SpriteActor& actor, ActorMind::Point source);

// Thinks and moves for one step. Returns false while the actor has no reason to
// leave its patrol, which then continues as usual.
bool update(const ActorScene& scene, std::vector<SpriteActor>& actors, std::size_t index,
    double deltaSeconds, bool& routeBudget);

// Whether the actor keeps its whole body on the floor where it stands, away from ledges, and inside its area.
// One that is already out may go anywhere but down.
bool mayStep(const SpriteActor& actor, const Sprite& sprite, const WorldMap& map, ActorMind::Point to) noexcept;

// Whether a ranged actor may start or continue a burst.
bool mayShoot(const std::vector<SpriteActor>& actors, const SpriteActor& actor) noexcept;

}
