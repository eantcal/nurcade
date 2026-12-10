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
};

struct WorldMesh {
    std::vector<WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<WorldMeshQuad> quads;
};

class WorldMeshBuilder {
public:
    // Builds the static, opaque geometry of structured blocks in the loaded layer.
    // Transparent spans, animated materials and the packed-cell fallback are deferred.
    WorldMesh build(const WorldMap& map) const;
};
