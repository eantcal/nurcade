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

bool SpriteCollection::bodyBlocksPath(Point from, Point to, double radius, const Sprite* mover, bool includePlayer) const noexcept
{
    const auto dx = to.first - from.first, dy = to.second - from.second;
    const auto length2 = dx * dx + dy * dy;
    const auto hits = [&](double x, double y, double otherRadius) {
        const auto limit = (radius + otherRadius) * (radius + otherRadius);
        const auto ox = x - from.first, oy = y - from.second;
        const auto projection = ox * dx + oy * dy;
        // Allow separation from an overlap in an old save, never a crossing.
        if (length2 > 0 && projection <= 0) return false;
        const auto t = length2 > 0 ? std::min(1.0, projection / length2) : 0.0;
        const auto ex = ox - t * dx, ey = oy - t * dy;
        return ex * ex + ey * ey < limit;
    };
    if (includePlayer && mover && m_playerRadius > 0 && hits(m_player.first, m_player.second, m_playerRadius)) return true;
    for (const auto& other : m_sprites) {
        if (&other != mover && other.visible && other.solidBody && hits(other.x, other.y, other.collisionRadius))
            return true;
    }
    return false;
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
    if (sprite->solidBody && bodyBlocksPath({ sprite->x, sprite->y }, { nextX, nextY },
            sprite->collisionRadius, sprite)) {
        return false;
    }
    if (collisionMode == CollisionMode::BlockSolidWalls
        && map.blocksMovement({ sprite->x, sprite->y }, { nextX, nextY },
            std::max(0.0, sprite->collisionRadius))) {
        return false;
    }

    sprite->x = nextX;
    sprite->y = nextY;
    return true;
}
