// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Color.h"
#include "Texture.h"

#include <array>

// Where a frame of a weapon shows its digits: the corners of the number in pixels, clockwise from the top left.
using CounterCorners = std::array<std::array<double, 2>, 4>;

// Writes the rounds left on the display of a weapon, as slanted as the display itself.
void drawAmmoCounter(Texture& frame, const CounterCorners& corners, int rounds, int digits, Color color);
