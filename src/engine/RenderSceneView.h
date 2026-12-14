// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Sprite.h"

#include <cstddef>
#include <array>
#include <span>

class Player;
class ViewWeapon;
class WorldMap;

inline constexpr std::array<float, 16> kIdentityModelTransform{
    1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 1, 0,
    0, 0, 0, 1
};

struct ModelPose {
    std::size_t modelIndex;
    std::array<float, 16> transform = kIdentityModelTransform;
};

// Borrowed, read-only scene data. The caller keeps it alive for the frame.
struct RenderSceneView {
    const Player& camera;
    const WorldMap& map;
    std::span<const Sprite> sprites{};
    const ViewWeapon* viewWeapon = nullptr;
    std::span<const ModelPose> modelPoses{};
};
