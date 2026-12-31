// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <array>
#include <vector>

// Plasma that an enemy shoots besides its own attack, for example while it runs up to bite.
struct ActorLauncher {
    double damage = 0.0; // Zero for no launcher.
    double speedCells = 5.0;
    double rangeCells = 5.0;
    double intervalSeconds = 2.5; // Between two volleys. In each one the muzzles shoot in turn.
    std::array<double, 3> color{ 0.16, 1.0, 0.42 };
    std::vector<std::array<double, 3>> muzzles{ { 0.0, 0.5, 0.2 } }; // Aside, up and ahead, as shares of the height of the enemy.
};
