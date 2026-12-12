// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>

void SpriteCollection::advanceAnimations(
    double deltaSeconds,
    const std::vector<std::size_t>& excludedSpriteIndices) noexcept
{
    if (deltaSeconds <= 0.0) {
        return;
    }

    for (std::size_t index = 0; index < m_sprites.size(); ++index) {
        if (std::find(excludedSpriteIndices.begin(), excludedSpriteIndices.end(), index)
            != excludedSpriteIndices.end()) {
            continue;
        }

        m_sprites[index].advanceAnimation(deltaSeconds);
    }
}

bool SpriteCollection::move(
    std::size_t index,
    double dx,
    double dy,
    const WorldMap& map,
    CollisionMode collisionMode) noexcept
{
    auto* sprite = get(index);
    if (!sprite) {
        return false;
    }

    const auto nextX = sprite->x + dx;
    const auto nextY = sprite->y + dy;
    if (collisionMode == CollisionMode::BlockSolidWalls
        && map.blocksMovement({ sprite->x, sprite->y }, { nextX, nextY },
            std::max(0.0, sprite->collisionRadius))) {
        return false;
    }

    sprite->x = nextX;
    sprite->y = nextY;
    return true;
}
