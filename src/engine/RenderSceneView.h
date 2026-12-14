// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Sprite.h"

#include <cstddef>
#include <optional>
#include <span>

class Player;
class ViewWeapon;
class WorldMap;

struct ModelLift {
    std::size_t modelIndex;
    float height;
};

// Borrowed, read-only scene data. The caller keeps it alive for the frame.
struct RenderSceneView {
    const Player& camera;
    const WorldMap& map;
    std::span<const Sprite> sprites{};
    const ViewWeapon* viewWeapon = nullptr;
    std::optional<ModelLift> modelLift{};
};
