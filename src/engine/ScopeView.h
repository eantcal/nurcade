// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Texture.h"

#include <memory>

// What the player sees around the picture through a telescopic sight: the tube and the reticle.
std::shared_ptr<const Texture> drawScope(int width, int height);
