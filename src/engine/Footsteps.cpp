// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Footsteps.h"

#include "LandingIntro.h"

#include <cmath>

std::optional<Footsteps::Step> Footsteps::advance(
    const WorldMap& map, WorldMap::Point2d from, WorldMap::Point2d to, bool running)
{
    const auto distance = std::hypot(
        (to.first - from.first) / map.getCellDx(), (to.second - from.second) / map.getCellDy());
    if (distance <= 0.0) {
        return std::nullopt;
    }
    const auto stride = running ? 1.22 : 0.84;
    m_distance += distance;
    if (m_distance < stride) {
        return std::nullopt;
    }
    m_distance = std::fmod(m_distance, stride);

    using nu::rcade::FootstepMaterial;
    const WorldModelMesh* support = nullptr;
    map.groundHeightAt(to.first, to.second, &support);
    auto material = map.floorFootstepMaterialAt(to.first, to.second);
    if (support) {
        material = support->assetName == kDropshipAsset ? FootstepMaterial::Metal : support->footstepMaterial;
    }
    const char* name = nullptr;
    switch (material) {
    case FootstepMaterial::Silent: return std::nullopt;
    case FootstepMaterial::Stone: name = "stone"; break;
    case FootstepMaterial::Tile: name = "tile"; break;
    case FootstepMaterial::Metal: name = "metal"; break;
    case FootstepMaterial::Wood: name = "wood"; break;
    }
    m_variant = m_variant % 3 + 1;
    return Step{ std::string("step-") + name + '-' + std::to_string(m_variant) + ".ogg", running ? 62 : 52 };
}
