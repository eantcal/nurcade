// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <functional>

// The image in another size, on top of what is behind it: the color of every row, from 0 at the top.
// The canvases of the HUD draw pictures without transparency.
Texture logoPicture(const Texture& image, int width, int height, const std::function<HudColor(int row)>& behind);

// The largest place for the image inside the area, with its own proportions, at the top left.
HudRect fitted(const Texture& image, const HudRect& area);
