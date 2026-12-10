// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Sprite.h"

#include <cstddef>
#include <utility>
#include <vector>

class WorldMap;

class SpriteCollection {
public:
    enum class CollisionMode {
        PassThroughWalls,
        BlockSolidWalls
    };

    std::size_t add(Sprite sprite) {
        m_sprites.push_back(std::move(sprite));
        return m_sprites.size() - 1;
    }

    void clear() noexcept {
        m_sprites.clear();
    }

    const std::vector<Sprite>& all() const noexcept {
        return m_sprites;
    }

    Sprite* get(std::size_t index) noexcept {
        return index < m_sprites.size() ? &m_sprites[index] : nullptr;
    }

    const Sprite* get(std::size_t index) const noexcept {
        return index < m_sprites.size() ? &m_sprites[index] : nullptr;
    }

    void advanceAnimations(
        double deltaSeconds,
        const std::vector<std::size_t>& excludedSpriteIndices = {}) noexcept;

    bool move(
        std::size_t index,
        double dx,
        double dy,
        const WorldMap& map,
        CollisionMode collisionMode = CollisionMode::BlockSolidWalls) noexcept;

private:
    std::vector<Sprite> m_sprites;
};
