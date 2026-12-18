// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "Hud.h"
#include "Texture.h"

#include <utility>
#include <vector>

// The floor map that the guide projects: the same content as the minimap plus the way to go.
// The map fills the square at the top. The light from the lens widens below it.
inline constexpr int kHologramWidth = 448;
inline constexpr int kHologramHeight = 512;

// The route starts after the player and ends at the destination, in world units. It may be empty.
void paintMapHologram(Texture& image, const MinimapView& view,
    const std::vector<std::pair<double, double>>& route, double seconds);
