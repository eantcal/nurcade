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
#include <optional>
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

// How far the steps of a cell go above and below its slope.
double halfStep(const BlockDefinition* block) noexcept
{
    return block && block->ramp && block->ramp->steps > 0 ? 0.5 * block->ramp->rise / block->ramp->steps : 0.0;
}

// Steps along the slope of a ramp. Each one is as far above the slope at its front as it is below it at its back.
void appendStairs(WorldMesh& mesh, const WorldMap& map, int row, int col, const CellBounds& bounds, const BlockDefinition& block)
{
    const auto& ramp = *block.ramp;
    const auto [west, east, north, south] = bounds;
    // Going up, from the left end of the first step.
    struct Corner { float x, z; };
    std::array<Corner, 4> corner{}; // Low left, low right, high right, high left.
    std::array<std::array<int, 2>, 4> beside{}; // The row and the column beyond the low end, the right, the high end and the left.
    switch (ramp.uphill) {
    case WallFace::North:
        corner = { { { west, south }, { east, south }, { east, north }, { west, north } } };
        beside = { { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } } };
        break;
    case WallFace::East:
        corner = { { { west, north }, { west, south }, { east, south }, { east, north } } };
        beside = { { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } } };
        break;
    case WallFace::South:
        corner = { { { east, north }, { west, north }, { west, south }, { east, south } } };
        beside = { { { -1, 0 }, { 0, -1 }, { 1, 0 }, { 0, 1 } } };
        break;
    case WallFace::West:
        corner = { { { east, south }, { east, north }, { west, north }, { west, south } } };
        beside = { { { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } } };
        break;
    }
    const auto depth = static_cast<double>(map.getCellDy());
    const auto sideTexture = block.floor.sideTextureKey ? block.floor.sideTextureKey : block.floor.textureKey;
    const auto at = [&](int side, double along) -> Corner { // Side 0 is the left.
        const auto& low = corner[side], &high = corner[3 - side];
        return { static_cast<float>(std::lerp(low.x, high.x, along)), static_cast<float>(std::lerp(low.z, high.z, along)) };
    };
    // From the first corner to the second, left to right for who looks at it.
    const auto upright = [&](Corner from, Corner to, std::array<double, 2> bottom, double top, float u0, float u1) {
        if (bottom[0] >= top && bottom[1] >= top) return;
        // By height, so that the courses of the stones go on from step to step.
        const auto v = [&](double height) { return static_cast<float>(-height / depth); };
        appendQuad(mesh, sideTexture, {{
            { from.x, static_cast<float>(bottom[0]), from.z, u0, v(bottom[0]) }, { to.x, static_cast<float>(bottom[1]), to.z, u1, v(bottom[1]) },
            { to.x, static_cast<float>(top), to.z, u1, v(top) }, { from.x, static_cast<float>(top), from.z, u0, v(top) },
        }});
    };
    // The floor beyond a side, at the ends that touch these two corners.
    const auto floorBeyond = [&](int side, Corner first, Corner second) -> std::array<double, 2> {
        const auto r = row + beside[side][0], c = col + beside[side][1];
        const auto heights = map.floorCornerHeights(r, c);
        const auto height = [&](Corner point) {
            const auto isEast = point.x == static_cast<float>(c + 1) * map.getCellDx();
            const auto isSouth = point.z == static_cast<float>(r + 1) * map.getCellDy();
            return heights[isEast ? (isSouth ? 2 : 3) : (isSouth ? 1 : 0)];
        };
        const auto drop = r >= 0 && c >= 0 && r < map.getRowCount() && c < map.getColCount() ? halfStep(map.blockAtCell(r, c)) : 0.0;
        return { height(first) - drop, height(second) - drop };
    };
    const auto sameStairs = [&](int side) {
        const auto r = row + beside[side][0], c = col + beside[side][1];
        const auto* other = r >= 0 && c >= 0 && r < map.getRowCount() && c < map.getColCount() ? map.blockAtCell(r, c) : nullptr;
        return other && other->ramp && other->ramp->uphill == ramp.uphill && other->ramp->rise == ramp.rise
            && other->ramp->steps == ramp.steps && other->floor.height == block.floor.height;
    };

    const auto rise = static_cast<double>(ramp.rise) / ramp.steps;
    const auto right = sameStairs(1) ? std::nullopt : std::optional{ floorBeyond(1, corner[1], corner[2]) };
    const auto left = sameStairs(3) ? std::nullopt : std::optional{ floorBeyond(3, corner[0], corner[3]) };
    for (int step = 0; step < ramp.steps; ++step) {
        const auto front = static_cast<double>(step) / ramp.steps, back = static_cast<double>(step + 1) / ramp.steps;
        const auto top = block.floor.height + rise * (step + 0.5);
        const auto vertex = [&](Corner point) -> WorldMeshVertex {
            return { point.x, static_cast<float>(top), point.z, (point.x - west) / (east - west), (point.z - north) / (south - north) };
        };
        appendQuad(mesh, block.floor.textureKey, {{ vertex(at(0, front)), vertex(at(1, front)), vertex(at(1, back)), vertex(at(0, back)) }});
        upright(at(0, front), at(1, front), step ? std::array{ top - rise, top - rise } : floorBeyond(0, corner[0], corner[1]), top, 0, 1);
        const auto f = static_cast<float>(front), b = static_cast<float>(back);
        if (right) upright(at(1, front), at(1, back), { std::lerp((*right)[0], (*right)[1], front), std::lerp((*right)[0], (*right)[1], back) }, top, f, b);
        if (left) upright(at(0, back), at(0, front), { std::lerp((*left)[0], (*left)[1], back), std::lerp((*left)[0], (*left)[1], front) }, top, 1 - b, 1 - f);
    }
    // Where the ground falls away behind the last step.
    upright(corner[2], corner[3], floorBeyond(2, corner[2], corner[3]), block.floor.height + ramp.rise - 0.5 * rise, 0, 1);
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
        const auto r = row + neighborRows[edge], c = col + neighborCols[edge];
        auto neighbor = map.floorCornerHeights(r, c);
        if (r >= 0 && c >= 0 && r < map.getRowCount() && c < map.getColCount()) {
            // Down to the lowest point of its steps.
            for (auto& height : neighbor) height -= halfStep(map.blockAtCell(r, c));
        }
        const auto lowerStart = neighbor[(edge + 3) % corners.size()];
        const auto lowerEnd = neighbor[(edge + 2) % corners.size()];
        const auto gapStart = heights[edge] - lowerStart;
        const auto gapEnd = heights[next] - lowerEnd;
        if (gapStart <= 0 && gapEnd <= 0) {
            continue;
        }

        const auto start = gapStart < 0 ? gapStart / (gapStart - gapEnd) : 0.0;
        const auto end = gapEnd < 0 ? gapStart / (gapStart - gapEnd) : 1.0;
        // A low edge shows the whole image. A high wall repeats it at its natural size.
        const bool high = std::max(gapStart, gapEnd) > map.getCellDy();
        const auto vertex = [&](double t, double from, double to, float v) -> WorldMeshVertex {
            if (high) v = static_cast<float>(-std::lerp(from, to, t) / map.getCellDy());
            return {
                static_cast<float>(std::lerp(corners[edge].x, corners[next].x, t)),
                static_cast<float>(std::lerp(from, to, t)),
                static_cast<float>(std::lerp(corners[edge].z, corners[next].z, t)),
                static_cast<float>(t), v,
            };
        };
        appendQuad(mesh, floor.sideTextureKey ? floor.sideTextureKey : floor.textureKey, {{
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
            if (block->floor.present && halfStep(block) > 0) {
                appendStairs(mesh, map, row, column, bounds, *block);
            }
            else if (map.hasRampTerrain()) {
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
                const auto firstVertex = mesh.vertices.size();
                appendWallSpan(mesh, footprint, span, wallFace, blockHeight);
                appendWallUnderside(mesh, footprint, *block, span);
                appendBoundedWallTop(mesh, footprint, *block, span);
                if (map.hasRampTerrain() && span.footprint && span.kind == WallSpanKind::Solid && blockHeight > cellDepth) {
                    // On a raised floor the image keeps its natural size, in line with the stones below.
                    for (auto i = firstVertex; i + 3 < mesh.vertices.size(); i += 4) {
                        const bool flat = mesh.vertices[i].y == mesh.vertices[i + 2].y;
                        for (auto k = i; k < i + 4; ++k) {
                            auto& vertex = mesh.vertices[k];
                            if (flat) vertex.u = (vertex.x - bounds.west) / cellWidth;
                            vertex.v = flat ? (vertex.z - bounds.north) / cellDepth : -vertex.y / cellDepth;
                        }
                    }
                }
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
