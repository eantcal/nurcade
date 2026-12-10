// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "MapCell.h"

#include <cstddef>
#include <cstdint>
#include <vector>

class WorldMap;

// Positions use world units: X east, Y up, Z south. UV origin is top-left.
struct WorldMeshVertex {
    float x;
    float y;
    float z;
    float u;
    float v;
};

struct WorldMeshQuad {
    static constexpr std::size_t kIndexCount = 6;

    MapCell::TextureKey textureKey;
    std::size_t firstIndex;
    bool cutout;
};

struct WorldMesh {
    std::vector<WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<WorldMeshQuad> quads;
};

class WorldMeshBuilder {
public:
    // Builds static geometry for structured blocks, including the two sides of transparent wall faces.
    // Animated materials and the packed-cell fallback are deferred.
    WorldMesh build(const WorldMap& map) const;
};
