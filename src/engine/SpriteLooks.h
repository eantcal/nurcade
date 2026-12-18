// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Color.h"
#include "MapCell.h"
#include "Sprite.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

class Texture;
class WorldMap;

// The appearance shared by all sprites of one set.
struct SpriteLook {
    DirectionalSpriteFrames frames;
    std::vector<SpriteAnimationClip> animations;
    Color transparentColor = makeColor(0, 0, 0);
};
using SpriteLooks = std::map<std::string, SpriteLook>;

struct SpriteLookSource {
    std::string directory; // Sprite set files are relative to it. Ends with a separator unless empty.
    MapCell::TextureResourceKey firstTextureKey = 0x100;
    bool skipModelImages = false; // Sets drawn as 3D models do not need their flat images.
    std::function<std::shared_ptr<Texture>(const std::string& file, int width, int height)> loadTexture;
    std::function<void(double fraction)> reportProgress; // Optional.
    std::function<void(const std::string& message)> reportError;
};

// Sets that cannot be read are reported and left out.
SpriteLooks loadSpriteLooks(const std::vector<std::string>& files, const SpriteLookSource& source, WorldMap& map);
