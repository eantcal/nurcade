// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "WorldMeshBuilder.h"
#include "WorldBlock.h"
#include "WorldMap.h"

#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {

using nu::rcade::BlockSurface;
using nu::rcade::WallFace;
using nu::rcade::WallSpan;
using nu::rcade::WallSpanKind;

struct CellBounds {
    float west;
    float east;
    float north;
    float south;
};

void appendQuad(
    WorldMesh& mesh,
    MapCell::TextureKey texture,
    const std::array<WorldMeshVertex, 4>& vertices,
    bool cutout = false)
{
    if (!texture || MapCell::isTransparentTexture(texture)) {
        return;
    }

    if (mesh.vertices.size() > (std::numeric_limits<std::uint32_t>::max)() - 3) {
        throw std::length_error("World mesh exceeds 32-bit vertex indices.");
    }

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.quads.push_back({ texture, mesh.indices.size(), cutout });
    mesh.vertices.insert(mesh.vertices.end(), vertices.begin(), vertices.end());
    mesh.indices.insert(mesh.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
}

void appendHorizontalSurface(
    WorldMesh& mesh,
    const CellBounds& bounds,
    const BlockSurface& surface,
    bool ceiling)
{
    if (!surface.present) {
        return;
    }

    const auto [west, east, north, south] = bounds;
    const auto y = static_cast<float>(surface.height);
    std::array<WorldMeshVertex, 4> corners{{
        { west, y, north, 0, 0 },
        { west, y, south, 0, 1 },
        { east, y, south, 1, 1 },
        { east, y, north, 1, 0 },
    }};
    if (ceiling) {
        std::swap(corners[1], corners[3]);
    }

    appendQuad(mesh, surface.textureKey, corners);
}

void appendWallSpan(WorldMesh& mesh, const CellBounds& bounds, const WallSpan& span)
{
    if (span.top <= span.bottom) {
        return;
    }

    const auto [west, east, north, south] = bounds;
    const auto bottom = static_cast<float>(span.bottom);
    const auto top = static_cast<float>(span.top);
    const bool cutout = span.kind == WallSpanKind::Transparent;

    // Counterclockwise viewed from outside, with U increasing from left to right.
    appendQuad(mesh, span.textureForFace(WallFace::North), {{
        { east, bottom, north, 0, 1 },
        { west, bottom, north, 1, 1 },
        { west, top, north, 1, 0 },
        { east, top, north, 0, 0 },
    }}, cutout);
    appendQuad(mesh, span.textureForFace(WallFace::East), {{
        { east, bottom, south, 0, 1 },
        { east, bottom, north, 1, 1 },
        { east, top, north, 1, 0 },
        { east, top, south, 0, 0 },
    }}, cutout);
    appendQuad(mesh, span.textureForFace(WallFace::South), {{
        { west, bottom, south, 0, 1 },
        { east, bottom, south, 1, 1 },
        { east, top, south, 1, 0 },
        { west, top, south, 0, 0 },
    }}, cutout);
    appendQuad(mesh, span.textureForFace(WallFace::West), {{
        { west, bottom, north, 0, 1 },
        { west, bottom, south, 1, 1 },
        { west, top, south, 1, 0 },
        { west, top, north, 0, 0 },
    }}, cutout);
}

} // namespace

WorldMesh WorldMeshBuilder::build(const WorldMap& map) const
{
    WorldMesh mesh;
    const auto cellWidth = static_cast<float>(map.getCellDx());
    const auto cellDepth = static_cast<float>(map.getCellDy());

    for (int row = 0; row < map.getRowCount(); ++row) {
        for (int column = 0; column < map.getColCount(); ++column) {
            const auto* block = map.blockAtCell(row, column);
            if (!block) {
                continue;
            }

            const CellBounds bounds{
                static_cast<float>(column) * cellWidth,
                static_cast<float>(column + 1) * cellWidth,
                static_cast<float>(row) * cellDepth,
                static_cast<float>(row + 1) * cellDepth,
            };

            appendHorizontalSurface(mesh, bounds, block->floor, false);
            appendHorizontalSurface(mesh, bounds, block->ceiling, true);
            for (const auto& span : block->walls) {
                appendWallSpan(mesh, bounds, span);
            }
        }
    }

    return mesh;
}
