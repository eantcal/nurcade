// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "WorldBlock.h"

#include <cstddef>
#include <cstdint>
#include <optional>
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

struct WorldMeshDoorFace {
    int row;
    int column;
    std::size_t spanIndex;
    nu::rcade::WallFace face = nu::rcade::WallFace::North;
    bool interior = false;
};

struct WorldMeshQuad {
    static constexpr std::size_t kIndexCount = 6;

    MapCell::TextureKey textureKey;
    std::size_t firstIndex;
    bool cutout;
    std::optional<WorldMeshDoorFace> doorFace;
};

struct WorldMesh {
    std::vector<WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<WorldMeshQuad> quads;
};

class WorldMeshBuilder {
public:
    // Builds static geometry for structured blocks, including the two sides of transparent wall faces.
    // Door faces retain their cell and span so their material can be resolved each frame.
    WorldMesh build(const WorldMap& map) const;
};
