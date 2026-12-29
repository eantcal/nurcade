// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "WorldBlock.h"

#include <array>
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
    float light = 1.0f;
    std::array<float, 3> normal{}; // Of a model. Zero on flat surfaces, which get it from their triangles.
};

struct WorldMeshWallFace {
    int row;
    int column;
    std::size_t spanIndex;
    nu::rcade::WallFace face = nu::rcade::WallFace::North;
    bool interior = false;
    bool door = false;
};

struct WorldMeshSurface {
    static constexpr std::size_t kQuadIndexCount = 6;

    MapCell::TextureKey textureKey;
    std::size_t firstIndex;
    bool cutout;
    std::optional<WorldMeshWallFace> wallFace;
    std::size_t indexCount = kQuadIndexCount;
    std::optional<std::size_t> modelIndex;
    // Water: the current at the corners north-west, north-east, south-west and south-east, in cells per second.
    std::optional<std::array<std::array<float, 2>, 4>> flow{};
};

struct WorldMesh {
    std::vector<WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<WorldMeshSurface> surfaces;
};

class WorldMeshBuilder {
public:
    // Builds static geometry for structured blocks, including the two sides of transparent wall faces.
    // Faces with animated materials retain their cell and span for per-frame texture selection.
    WorldMesh build(const WorldMap& map) const;
};
