// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Texture.h"

#include <memory>
#include <string>

// Reads an image as BGRA pixels, scaled to the given size. Zero keeps the size of the image.
// Returns null when the file is missing or cannot be decoded.
std::shared_ptr<Texture> loadTextureFromFile(
    const std::string& path,
    int width,
    int height);
