// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "WorldMeshBuilder.h"
#include "WorldBlock.h"
#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace {

using nu::rcade::BlockDefinition;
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

CellBounds wallBounds(const CellBounds& cell, const WallSpan& wall)
{
    if (const auto& bounds = wall.footprint) {
        return { std::lerp(cell.west, cell.east, bounds->minX), std::lerp(cell.west, cell.east, bounds->maxX),
            std::lerp(cell.north, cell.south, bounds->minZ), std::lerp(cell.north, cell.south, bounds->maxZ) };
    }
    return cell;
}

void appendQuad(
    WorldMesh& mesh,
    MapCell::TextureKey texture,
    const std::array<WorldMeshVertex, 4>& vertices,
    bool cutout = false,
    std::optional<WorldMeshWallFace> wallFace = {})
{
    if (!wallFace && (!texture || MapCell::isTransparentTexture(texture))) {
        return;
    }

    if (mesh.vertices.size() > (std::numeric_limits<std::uint32_t>::max)() - 3) {
        throw std::length_error("World mesh exceeds 32-bit vertex indices.");
    }

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.surfaces.push_back({ texture, mesh.indices.size(), cutout, wallFace });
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

// Cells of water that touch share the current of their common corner, so that it turns without a seam.
std::array<float, 2> currentAtCorner(const WorldMap& map, int row, int column) noexcept
{
    std::array<float, 2> sum{};
    int cells = 0;
    for (const auto& [y, x] : { std::pair{ row - 1, column - 1 }, { row - 1, column }, { row, column - 1 }, { row, column } }) {
        const auto* block = y >= 0 && x >= 0 && y < map.getRowCount() && x < map.getColCount() ? map.blockAtCell(y, x) : nullptr;
        if (block && block->floor.liquid) {
            sum[0] += block->floor.liquid->flowEast;
            sum[1] += block->floor.liquid->flowSouth;
            ++cells;
        }
    }
    return cells ? std::array{ sum[0] / cells, sum[1] / cells } : sum;
}

void appendTerrainFloor(WorldMesh& mesh, const WorldMap& map, int row, int col,
    const CellBounds& bounds, const BlockSurface& floor)
{
    if (!floor.present) {
        return;
    }

    const auto [west, east, north, south] = bounds;
    const auto heights = map.floorCornerHeights(row, col);
    const std::array<WorldMeshVertex, 4> corners{{
        { west, static_cast<float>(heights[0]), north, 0, 0 },
        { west, static_cast<float>(heights[1]), south, 0, 1 },
        { east, static_cast<float>(heights[2]), south, 1, 1 },
        { east, static_cast<float>(heights[3]), north, 1, 0 },
    }};
    appendQuad(mesh, floor.textureKey, corners);

    // Close the vertical gap where this floor is higher than its neighbor.
    constexpr std::array<int, 4> neighborRows{ 0, 1, 0, -1 };
    constexpr std::array<int, 4> neighborCols{ -1, 0, 1, 0 };
    for (std::size_t edge = 0; edge < corners.size(); ++edge) {
        const auto next = (edge + 1) % corners.size();
        const auto neighbor = map.floorCornerHeights(row + neighborRows[edge], col + neighborCols[edge]);
        const auto lowerStart = neighbor[(edge + 3) % corners.size()];
        const auto lowerEnd = neighbor[(edge + 2) % corners.size()];
        const auto gapStart = heights[edge] - lowerStart;
        const auto gapEnd = heights[next] - lowerEnd;
        if (gapStart <= 0 && gapEnd <= 0) {
            continue;
        }

        const auto start = gapStart < 0 ? gapStart / (gapStart - gapEnd) : 0.0;
        const auto end = gapEnd < 0 ? gapStart / (gapStart - gapEnd) : 1.0;
        const auto vertex = [&](double t, double from, double to, float v) -> WorldMeshVertex {
            return {
                static_cast<float>(std::lerp(corners[edge].x, corners[next].x, t)),
                static_cast<float>(std::lerp(from, to, t)),
                static_cast<float>(std::lerp(corners[edge].z, corners[next].z, t)),
                static_cast<float>(t), v,
            };
        };
        appendQuad(mesh, floor.textureKey, {{
            vertex(start, lowerStart, lowerEnd, 1), vertex(end, lowerStart, lowerEnd, 1),
            vertex(end, heights[edge], heights[next], 0), vertex(start, heights[edge], heights[next], 0),
        }});
    }
}

void appendWallFace(
    WorldMesh& mesh,
    const WallSpan& span,
    WallFace face,
    std::array<WorldMeshVertex, 4> corners,
    std::optional<WorldMeshWallFace> wallFace,
    float blockHeight)
{
    if (!span.isFaceEnabled(face)) {
        return;
    }
    if (wallFace) {
        wallFace->face = face;
    }
    const auto texture = span.textureForFace(face);
    const bool cutout = span.kind == WallSpanKind::Transparent;
    if (!cutout && span.footprint && blockHeight > 0 && span.faceTextureKeys[static_cast<std::size_t>(face)]) {
        // Project a single wall tile across the opaque pieces around an opening.
        const auto& bounds = *span.footprint;
        const std::array<float, 4> uMin{ 1 - bounds.maxX, 1 - bounds.maxZ, bounds.minX, bounds.minZ };
        const std::array<float, 4> uMax{ 1 - bounds.minX, 1 - bounds.minZ, bounds.maxX, bounds.maxZ };
        const auto index = static_cast<std::size_t>(face);
        for (auto& vertex : corners) {
            vertex.u = std::lerp(uMin[index], uMax[index], vertex.u);
            vertex.v = 1 - vertex.y / blockHeight;
        }
    }
    appendQuad(mesh, texture, corners, cutout, wallFace);
    if (!cutout) {
        return;
    }

    // A ray can also exit the span through this face. Mirror U for the view from inside.
    std::swap(corners[1], corners[3]);
    for (auto& vertex : corners) {
        vertex.u = 1.0f - vertex.u;
    }
    const auto interior = span.interiorTextureKey ? span.interiorTextureKey : texture;
    if (wallFace) {
        wallFace->interior = true;
    }
    appendQuad(mesh, interior, corners, true, wallFace);
}

void appendWallSpan(
    WorldMesh& mesh,
    const CellBounds& bounds,
    const WallSpan& span,
    const std::optional<WorldMeshWallFace>& wallFace,
    float blockHeight)
{
    if (span.top <= span.bottom) {
        return;
    }

    const auto [west, east, north, south] = bounds;
    const auto bottom = static_cast<float>(span.bottom);
    const auto top = static_cast<float>(span.top);

    // Counterclockwise viewed from outside, with U increasing from left to right.
    appendWallFace(mesh, span, WallFace::North, {{
        { east, bottom, north, 0, 1 },
        { west, bottom, north, 1, 1 },
        { west, top, north, 1, 0 },
        { east, top, north, 0, 0 },
    }}, wallFace, blockHeight);
    appendWallFace(mesh, span, WallFace::East, {{
        { east, bottom, south, 0, 1 },
        { east, bottom, north, 1, 1 },
        { east, top, north, 1, 0 },
        { east, top, south, 0, 0 },
    }}, wallFace, blockHeight);
    appendWallFace(mesh, span, WallFace::South, {{
        { west, bottom, south, 0, 1 },
        { east, bottom, south, 1, 1 },
        { east, top, south, 1, 0 },
        { west, top, south, 0, 0 },
    }}, wallFace, blockHeight);
    appendWallFace(mesh, span, WallFace::West, {{
        { west, bottom, north, 0, 1 },
        { west, bottom, south, 1, 1 },
        { west, top, south, 1, 0 },
        { west, top, north, 0, 0 },
    }}, wallFace, blockHeight);
}

void appendWallUnderside(
    WorldMesh& mesh, const CellBounds& bounds, const BlockDefinition& block, const WallSpan& span)
{
    if (span.kind != WallSpanKind::Solid || span.bottom <= 0 || span.top <= span.bottom) {
        return;
    }

    const auto& ceiling = block.ceiling;
    if (ceiling.present && ceiling.height == span.bottom && ceiling.textureKey != 0
        && !MapCell::isTransparentTexture(ceiling.textureKey)) {
        return;
    }

    const auto coveredBelow = std::any_of(block.walls.begin(), block.walls.end(), [&](const WallSpan& below) {
        return below.kind == WallSpanKind::Solid && below.bottom < span.bottom && below.top >= span.bottom
            && (!below.footprint || below.footprint == span.footprint);
    });
    if (!coveredBelow) {
        appendHorizontalSurface(mesh, bounds, { span.textureKey, span.bottom, true }, true);
    }
}

void appendBoundedWallTop(WorldMesh& mesh, const CellBounds& bounds, const BlockDefinition& block, const WallSpan& span)
{
    if (!span.footprint || span.kind != WallSpanKind::Solid || (block.ceiling.present && span.top == block.ceiling.height)) {
        return;
    }
    const auto covered = std::any_of(block.walls.begin(), block.walls.end(), [&](const WallSpan& above) {
        return above.kind == WallSpanKind::Solid && above.bottom <= span.top && above.top > span.top
            && (!above.footprint || above.footprint == span.footprint);
    });
    if (!covered) {
        appendHorizontalSurface(mesh, bounds, { span.textureKey, span.top, true }, false);
    }
}

void appendWallSegment(WorldMesh& mesh, const CellBounds& bounds, const nu::rcade::WallSegment& segment)
{
    const auto x0 = std::lerp(bounds.west, bounds.east, segment.from[0]);
    const auto z0 = std::lerp(bounds.north, bounds.south, segment.from[1]);
    const auto x1 = std::lerp(bounds.west, bounds.east, segment.to[0]);
    const auto z1 = std::lerp(bounds.north, bounds.south, segment.to[1]);
    const auto bottom = static_cast<float>(segment.bottom);
    const auto top = static_cast<float>(segment.top);
    std::array<WorldMeshVertex, 4> corners{{
        { x0, bottom, z0, segment.u[0], segment.v[1] },
        { x1, bottom, z1, segment.u[1], segment.v[1] },
        { x1, top, z1, segment.u[1], segment.v[0] },
        { x0, top, z0, segment.u[0], segment.v[0] },
    }};
    appendQuad(mesh, segment.textureKey, corners);
    std::swap(corners[1], corners[3]);
    appendQuad(mesh, segment.textureKey, corners);
}

void appendColumn(WorldMesh& mesh, const WorldMap& map, const WorldColumn& column)
{
    constexpr std::uint32_t sides = 24;
    constexpr std::uint32_t vertexCount = 2 * (sides + 1) + 2 * (sides + 1);
    if (mesh.vertices.size() > (std::numeric_limits<std::uint32_t>::max)() - (vertexCount - 1)) {
        throw std::length_error("World mesh exceeds 32-bit vertex indices.");
    }

    const auto x = static_cast<float>(column.x);
    const auto z = static_cast<float>(column.y);
    const auto radius = static_cast<float>(column.radius);
    const auto bottom = static_cast<float>(map.floorHeightAt(column.x, column.y));
    const auto top = bottom + static_cast<float>(column.height);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto firstSideIndex = mesh.indices.size();
    std::array<std::array<float, 2>, sides> ring{};
    for (std::uint32_t i = 0; i < sides; ++i) {
        const auto angle = 2.0f * std::numbers::pi_v<float> * i / sides;
        ring[i] = { std::cos(angle), std::sin(angle) };
    }

    // Duplicate the seam vertices to wrap the texture once around the column.
    for (std::uint32_t i = 0; i <= sides; ++i) {
        const auto [nx, nz] = ring[i % sides];
        const auto u = 1.0f - static_cast<float>(i) / sides;
        const auto light = 0.68f + 0.32f * (std::max)(0.0f, -0.8f * nx - 0.6f * nz);
        mesh.vertices.push_back({ x + radius * nx, bottom, z + radius * nz, u, 1, light });
        mesh.vertices.push_back({ x + radius * nx, top, z + radius * nz, u, 0, light });
    }
    for (std::uint32_t i = 0; i < sides; ++i) {
        const auto v = base + 2 * i;
        mesh.indices.insert(mesh.indices.end(), { v, v + 1, v + 3, v, v + 3, v + 2 });
    }
    mesh.surfaces.push_back({ column.textureKey, firstSideIndex, false, {}, mesh.indices.size() - firstSideIndex });

    const auto firstCapIndex = mesh.indices.size();
    for (const auto capHeight : { top, bottom }) {
        const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({ x, capHeight, z, 0.5f, 0.5f });
        for (const auto& [nx, nz] : ring) {
            mesh.vertices.push_back({ x + radius * nx, capHeight, z + radius * nz,
                0.5f + 0.5f * nx, 0.5f + 0.5f * nz });
        }
        for (std::uint32_t i = 0; i < sides; ++i) {
            const auto current = center + 1 + i;
            const auto next = center + 1 + (i + 1) % sides;
            if (capHeight == top) {
                mesh.indices.insert(mesh.indices.end(), { center, next, current });
            }
            else {
                mesh.indices.insert(mesh.indices.end(), { center, current, next });
            }
        }
    }
    mesh.surfaces.push_back({ column.textureKey, firstCapIndex, false, {}, mesh.indices.size() - firstCapIndex });
}

void appendModel(WorldMesh& mesh, const WorldMap& map, const WorldModel& model, std::size_t modelIndex)
{
    const auto& asset = *model.mesh;
    if (mesh.vertices.size() + asset.vertices.size() > (std::numeric_limits<std::uint32_t>::max)()) {
        throw std::length_error("World mesh exceeds 32-bit vertex indices.");
    }

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto firstIndex = mesh.indices.size();
    const auto height = static_cast<float>(model.height);
    const auto floor = static_cast<float>(map.modelBaseHeight(model));
    const auto angle = std::remainder(model.yawDegrees, 360.0) * std::numbers::pi / 180.0;
    const auto cs = static_cast<float>(std::cos(angle));
    const auto sn = static_cast<float>(std::sin(angle));
    for (const auto& vertex : asset.vertices) {
        const auto [x, y, z] = vertex.position;
        const auto [nx, ny, nz] = vertex.normal;
        const auto east = nx * cs - nz * sn;
        const auto south = nx * sn + nz * cs;
        const auto light = 0.68f + 0.32f * std::clamp(-0.45f * east + 0.8f * ny - 0.4f * south, 0.0f, 1.0f);
        mesh.vertices.push_back({
            static_cast<float>(model.x) + height * (x * cs - z * sn),
            floor + height * y,
            static_cast<float>(model.y) + height * (x * sn + z * cs),
            vertex.uv[0], vertex.uv[1], light, { east, ny, south }
        });
    }
    for (const auto index : asset.indices) {
        mesh.indices.push_back(base + index);
    }
    mesh.surfaces.push_back({ asset.textureKey, firstIndex, false, {}, asset.indices.size(), modelIndex });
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

            const auto floorSurface = mesh.surfaces.size();
            if (map.hasRampTerrain()) {
                appendTerrainFloor(mesh, map, row, column, bounds, block->floor);
            }
            else {
                appendHorizontalSurface(mesh, bounds, block->floor, false);
            }
            if (block->floor.liquid && mesh.surfaces.size() > floorSurface) {
                mesh.surfaces[floorSurface].flow = { currentAtCorner(map, row, column), currentAtCorner(map, row, column + 1),
                    currentAtCorner(map, row + 1, column), currentAtCorner(map, row + 1, column + 1) };
            }
            appendHorizontalSurface(mesh, bounds, block->ceiling, true);
            for (const auto& segment : block->wallSegments) {
                appendWallSegment(mesh, bounds, segment);
            }
            const auto& door = block->door;
            const bool hasDoorMaterials = door.enabled
                && (!door.animationTextureKeys.empty() || !door.lockedOverlayTextureKeysByKey.empty());
            const float blockHeight = block->hasBoundedWalls
                ? static_cast<float>(std::ranges::max_element(block->walls, {}, &WallSpan::top)->top) : 0.0f;
            for (std::size_t index = 0; index < block->walls.size(); ++index) {
                const auto& span = block->walls[index];
                std::optional<WorldMeshWallFace> wallFace;
                if (hasDoorMaterials || !span.baseAnimations.empty() || !span.overlayAnimations.empty() || span.glass) {
                    wallFace = WorldMeshWallFace{ row, column, index, WallFace::North, false, door.enabled };
                }
                const auto footprint = wallBounds(bounds, span);
                appendWallSpan(mesh, footprint, span, wallFace, blockHeight);
                appendWallUnderside(mesh, footprint, *block, span);
                appendBoundedWallTop(mesh, footprint, *block, span);
            }
        }
    }

    for (const auto& column : map.getColumns()) {
        appendColumn(mesh, map, column);
    }
    for (std::size_t index = 0; index < map.getModels().size(); ++index) {
        appendModel(mesh, map, map.getModels()[index], index);
    }
    return mesh;
}
