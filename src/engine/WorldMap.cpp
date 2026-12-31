// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <numbers>
#include <stdexcept>


/* -------------------------------------------------------------------------- */

namespace {

	using Point2d = WorldMap::Point2d;

	Point2d difference(Point2d a, Point2d b) noexcept
	{
		return { a.first - b.first, a.second - b.second };
	}

	double dot(Point2d a, Point2d b) noexcept
	{
		return a.first * b.first + a.second * b.second;
	}

	Point2d offsetFromSegment(Point2d point, Point2d from, Point2d to) noexcept
	{
		const auto direction = difference(to, from);
		const auto offset = difference(point, from);
		const auto lengthSquared = dot(direction, direction);
		const auto fraction = lengthSquared > 0.0
			? std::clamp(dot(offset, direction) / lengthSquared, 0.0, 1.0)
			: 0.0;
		return { offset.first - fraction * direction.first, offset.second - fraction * direction.second };
	}

	bool segmentsIntersect(Point2d a, Point2d b, Point2d c, Point2d d) noexcept
	{
		const auto overlap = [](double a0, double a1, double b0, double b1) {
			return std::min(a0, a1) <= std::max(b0, b1) && std::min(b0, b1) <= std::max(a0, a1);
		};
		const auto side = [](Point2d from, Point2d to, Point2d point) {
			const auto direction = difference(to, from);
			const auto offset = difference(point, from);
			return direction.first * offset.second - direction.second * offset.first;
		};
		return overlap(a.first, b.first, c.first, d.first)
			&& overlap(a.second, b.second, c.second, d.second)
			&& side(a, b, c) * side(a, b, d) <= 0.0
			&& side(c, d, a) * side(c, d, b) <= 0.0;
	}

	bool wallBlocksPath(Point2d from, Point2d to, Point2d wallFrom, Point2d wallTo, double radius) noexcept
	{
		if (radius <= 0.0) {
			return segmentsIntersect(from, to, wallFrom, wallTo);
		}

		const auto radiusSquared = radius * radius;
		const auto startOffset = offsetFromSegment(from, wallFrom, wallTo);
		if (dot(startOffset, startOffset) <= radiusSquared) {
			// A placement query must detect an overlap even when there is no motion.
			if (from == to) return dot(startOffset, startOffset) < radiusSquared;
			// A mover placed in contact with a wall can still move away or slide along it.
			return dot(startOffset, difference(to, from)) < 0.0;
		}

		if (segmentsIntersect(from, to, wallFrom, wallTo)) {
			return true;
		}

		// Once the segments are disjoint, the closest pair includes an endpoint.
		const auto endOffset = offsetFromSegment(to, wallFrom, wallTo);
		const auto firstTip = offsetFromSegment(wallFrom, from, to);
		const auto secondTip = offsetFromSegment(wallTo, from, to);
		return dot(endOffset, endOffset) <= radiusSquared
			|| dot(firstTip, firstTip) <= radiusSquared
			|| dot(secondTip, secondTip) <= radiusSquared;
	}

	struct CellBounds {
		double west;
		double east;
		double north;
		double south;

		bool blocksPath(Point2d from, Point2d to, double radius) const noexcept
		{
			const Point2d nw{ west, north }, ne{ east, north }, se{ east, south }, sw{ west, south };
			return (to.first >= west && to.first < east && to.second >= north && to.second < south)
				|| wallBlocksPath(from, to, nw, ne, radius)
				|| wallBlocksPath(from, to, ne, se, radius)
				|| wallBlocksPath(from, to, se, sw, radius)
				|| wallBlocksPath(from, to, sw, nw, radius);
		}
	};

	bool modelBoundsBlockPath(const CellBounds& bounds, Point2d from, Point2d to, double radius) noexcept
	{
		const Point2d nearest{
			std::clamp(from.first, bounds.west, bounds.east),
			std::clamp(from.second, bounds.north, bounds.south)
		};
		const auto offset = difference(from, nearest);
		const auto distanceSquared = dot(offset, offset);
		if (distanceSquared > radius * radius) {
			return bounds.blocksPath(from, to, radius);
		}

		// If a mover starts overlapping the object, let it slide or move out.
		const auto move = difference(to, from);
		if (from == to && distanceSquared < radius * radius) return true;
		if (distanceSquared > 0) {
			return dot(offset, move) < 0;
		}
		const std::array distances{
			from.first - bounds.west, bounds.east - from.first,
			from.second - bounds.north, bounds.south - from.second
		};
		const auto nearestEdge = *std::min_element(distances.begin(), distances.end());
		return !((distances[0] == nearestEdge && move.first < 0)
			|| (distances[1] == nearestEdge && move.first > 0)
			|| (distances[2] == nearestEdge && move.second < 0)
			|| (distances[3] == nearestEdge && move.second > 0));
	}

	CellBounds cellBounds(const WorldMap& map, int row, int col) noexcept
	{
		const auto width = static_cast<double>(map.getCellDx());
		const auto depth = static_cast<double>(map.getCellDy());
		return { col * width, (col + 1) * width, row * depth, (row + 1) * depth };
	}

	CellBounds wallBounds(const CellBounds& cell, const nu::rcade::WallSpan& wall) noexcept
	{
		if (const auto& bounds = wall.footprint) {
			return { std::lerp(cell.west, cell.east, bounds->minX), std::lerp(cell.west, cell.east, bounds->maxX),
				std::lerp(cell.north, cell.south, bounds->minZ), std::lerp(cell.north, cell.south, bounds->maxZ) };
		}
		return cell;
	}

	// The part of the way that crosses the bounds, from 0 to 1. The whole way when it only touches them.
	std::pair<double, double> crossing(const CellBounds& bounds, Point2d from, Point2d to, double radius) noexcept
	{
		double first = 0.0, last = 1.0;
		for (const auto& [start, end, low, high] : { std::array{ from.first, to.first, bounds.west - radius, bounds.east + radius },
			std::array{ from.second, to.second, bounds.north - radius, bounds.south + radius } }) {
			const auto length = end - start;
			if (std::abs(length) < 1e-9) continue;
			const auto a = (low - start) / length, b = (high - start) / length;
			first = std::max(first, std::min(a, b));
			last = std::min(last, std::max(a, b));
		}
		return first <= last ? std::pair{ first, last } : std::pair{ 0.0, 1.0 };
	}

	// Whether a path with these heights meets something between a bottom and a top.
	template <typename Heights>
	bool meets(const Heights& heights, const CellBounds& bounds, Point2d from, Point2d to, double radius,
		double bottom, double top) noexcept
	{
		const auto [first, last] = crossing(bounds, from, to, radius);
		const auto a = std::lerp(heights.from, heights.to, first), b = std::lerp(heights.from, heights.to, last);
		return std::max(a, b) + heights.thickness > bottom && std::min(a, b) < top;
	}

	bool isOpening(const nu::rcade::BlockDefinition& block, const nu::rcade::WallSpan& wall) noexcept
	{
		return wall.kind == nu::rcade::WallSpanKind::Transparent && (block.door.enabled || !wall.collision);
	}

	// The image that shows the opening: the last frame of a door.
	MapCell::TextureKey openingTexture(const nu::rcade::BlockDefinition& block, const nu::rcade::WallSpan& wall) noexcept
	{
		return block.door.enabled && !block.door.animationTextureKeys.empty()
			? block.door.animationTextureKeys.back() : wall.textureKey;
	}

	// Large bodies must still fit through the opening.
	double openingRadius(double radius, double width, double inset) noexcept
	{
		return std::min(radius, width * (0.5 - inset) * 0.4);
	}

	// Tests the visible frame of an open door. The insets are fractions of the image width, by texture.
	// Thin panels have one passage axis. Full cells can be crossed on either axis.
	bool hitsFrame(const CellBounds& cell, const nu::rcade::BlockDefinition& block,
		const std::array<float, 256>& insets, double defaultInset, bool squeeze,
		Point2d from, Point2d to, double bodyRadius) noexcept
	{
		for (const auto& wall : block.walls) {
			if (!isOpening(block, wall)) continue;
			const double measured = insets[openingTexture(block, wall)];
			const double inset = measured > 0.0 ? measured : defaultInset;
			if (inset <= 0.0) continue;
			const auto panel = wallBounds(cell, wall);
			const auto width = panel.east - panel.west;
			const auto depth = panel.south - panel.north;
			const auto xInset = width >= depth ? width * inset : width * 0.5;
			const auto yInset = depth >= width ? depth * inset : depth * 0.5;
			const auto radius = squeeze ? openingRadius(bodyRadius, std::max(width, depth), inset) : bodyRadius;
			for (double x : {panel.west, panel.east - xInset}) {
				for (double y : {panel.north, panel.south - yInset}) {
					if (CellBounds{x, x + xInset, y, y + yInset}.blocksPath(from, to, radius)) return true;
				}
			}
		}
		return false;
	}

	bool insideWorld(const WorldMap& map, Point2d point, double radius = 0.0) noexcept
	{
		return point.first >= radius && point.second >= radius
			&& point.first + radius < map.getMaxX() && point.second + radius < map.getMaxY();
	}

	double floorHeight(const nu::rcade::BlockDefinition* block, double u, double v) noexcept
	{
		if (!block || !block->floor.present) {
			return 0.0;
		}
		const double base = block->floor.height;
		if (!block->ramp) {
			return base;
		}
		const auto& ramp = *block->ramp;
		switch (ramp.uphill) {
		case nu::rcade::WallFace::North: return base + ramp.rise * (1.0 - v);
		case nu::rcade::WallFace::East: return base + ramp.rise * u;
		case nu::rcade::WallFace::South: return base + ramp.rise * v;
		case nu::rcade::WallFace::West: return base + ramp.rise * (1.0 - u);
		}
		return base;
	}

	struct CellRange {
		int firstCol;
		int lastCol;
		int firstRow;
		int lastRow;
	};

	CellRange sweptCellRange(const WorldMap& map, Point2d from, Point2d to, double radius) noexcept
	{
		const auto cellIndex = [](double coordinate, double size, int count) {
			return static_cast<int>(std::clamp(coordinate / size, 0.0, static_cast<double>(count - 1)));
		};
		const auto width = static_cast<double>(map.getCellDx());
		const auto depth = static_cast<double>(map.getCellDy());
		// Include the cells that end on the leading boundary as segments can have endpoints on cell edges.
		return {
			std::max(0, cellIndex(std::min(from.first, to.first) - radius, width, map.getColCount()) - 1),
			cellIndex(std::max(from.first, to.first) + radius, width, map.getColCount()),
			std::max(0, cellIndex(std::min(from.second, to.second) - radius, depth, map.getRowCount()) - 1),
			cellIndex(std::max(from.second, to.second) + radius, depth, map.getRowCount())
		};
	}

	std::string normalizeDoorKey(std::string key)
	{
		std::string normalized;
		normalized.reserve(key.size());
		for (char ch : key) {
			if (std::isalnum(static_cast<unsigned char>(ch))) {
				normalized.push_back(static_cast<char>(
					std::tolower(static_cast<unsigned char>(ch))));
			}
		}

		return normalized;
	}

	bool doorKeyringContains(
		const std::vector<std::string>& keyring,
		const std::string& requiredKey)
	{
		const auto normalizedRequired = normalizeDoorKey(requiredKey);
		if (normalizedRequired.empty()) {
			return true;
		}

		return std::find_if(
			keyring.begin(),
			keyring.end(),
			[&normalizedRequired](const std::string& key) {
				const auto normalizedKey = normalizeDoorKey(key);
				if (normalizedKey.empty()) {
					return false;
				}

				return normalizedKey == normalizedRequired
					|| normalizedKey.find(normalizedRequired) != std::string::npos
					|| normalizedRequired.find(normalizedKey) != std::string::npos;
			}) != keyring.end();
	}

	MapCell::TextureKey lockedDoorOverlayTexture(
		const nu::rcade::DoorDefinition& door,
		const std::vector<std::string>& keyring) noexcept
	{
		if (!door.enabled
			|| door.requiredKey.empty()
			|| doorKeyringContains(keyring, door.requiredKey)) {
			return 0;
		}

		const auto normalizedRequired = normalizeDoorKey(door.requiredKey);
		if (normalizedRequired.empty()) {
			return 0;
		}

		const auto exact = door.lockedOverlayTextureKeysByKey.find(normalizedRequired);
		if (exact != door.lockedOverlayTextureKeysByKey.end()) {
			return exact->second;
		}

		const auto fallback = door.lockedOverlayTextureKeysByKey.find("default");
		return fallback != door.lockedOverlayTextureKeysByKey.end()
			? fallback->second
			: 0;
	}

	MapCell::TextureKey textureAnimationFrame(
		const nu::rcade::WallTextureAnimation& animation,
		double timeSeconds) noexcept
	{
		if (animation.textureKeys.empty()
			|| animation.frameDurationSeconds <= 0.0) {
			return 0;
		}

		auto frameIndex = static_cast<size_t>(
			std::floor(std::max(0.0, timeSeconds) / animation.frameDurationSeconds));
		if (animation.loop) {
			frameIndex %= animation.textureKeys.size();
		}
		else if (frameIndex >= animation.textureKeys.size()) {
			frameIndex = animation.textureKeys.size() - 1;
		}

		return animation.textureKeys[frameIndex];
	}

	MapCell::TextureKey animatedTextureForFace(
		const std::vector<nu::rcade::WallTextureAnimation>& animations,
		nu::rcade::WallFace face,
		double timeSeconds) noexcept
	{
		const auto faceIndex = static_cast<int>(face);
		const nu::rcade::WallTextureAnimation* allFaces = nullptr;
		for (const auto& animation : animations) {
			if (animation.textureKeys.empty()) {
				continue;
			}

			if (animation.face == faceIndex) {
				return textureAnimationFrame(animation, timeSeconds);
			}

			if (animation.face < 0 && allFaces == nullptr) {
				allFaces = &animation;
			}
		}

		return allFaces != nullptr
			? textureAnimationFrame(*allFaces, timeSeconds)
			: 0;
	}

} // namespace


/* -------------------------------------------------------------------------- */

bool WorldMap::setMapInfo(const Cell* array, uint32_t rows, uint32_t cols)
{
	if (rows <= 0 || cols <= 0) {
		return false;
	}

	m_map.resize(rows);

	int i = 0;

	for (uint32_t r = 0; r < rows; ++r) {
		m_map[r].resize(cols);

		for (uint32_t c = 0; c < cols; ++c) {
			m_map[r][c] = array[i++];
		}
	}

	m_maxX = getCellDx() * getColCount();
	m_maxY = getCellDy() * getRowCount();
	m_doorStates.assign(
		rows,
		std::vector<DoorRuntimeState>(cols));

	return true; // success
}


/* -------------------------------------------------------------------------- */

bool WorldMap::solidWallSegmentBlocks(Point2d from, Point2d to, double radius) const noexcept
{
	if (!m_hasRampTerrain) {
		return segmentBlocksPath(from, to, radius, nullptr);
	}
	const auto heights = bodyHeights(from);
	return segmentBlocksPath(from, to, radius, &heights);
}

bool WorldMap::segmentBlocksPath(Point2d from, Point2d to, double radius, const PathHeights* heights) const noexcept
{
	if (m_solidSegmentBlockCount == 0 || !m_hasBlockIds || getRowCount() == 0 || getColCount() == 0) {
		return false;
	}

	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, radius);
	const auto width = static_cast<double>(getCellDx());
	const auto depth = static_cast<double>(getCellDy());

	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const auto* block = blockAtCell(row, col);
			if (block == nullptr) {
				continue;
			}
			const auto toWorld = [row, col, width, depth](const auto& point) -> Point2d {
				return { (col + static_cast<double>(point[0])) * width, (row + static_cast<double>(point[1])) * depth };
			};
			for (const auto& segment : block->wallSegments) {
				// Like the other walls, one that starts above the actors, such as the one over a door, is not in the way.
				const auto start = toWorld(segment.from), end = toWorld(segment.to);
				if (segment.collision && (heights || segment.bottom < static_cast<int32_t>(getCellDy()))
					&& wallBlocksPath(from, to, start, end, radius)
					&& (!heights || meets(*heights, { std::min(start.first, end.first), std::max(start.first, end.first),
						std::min(start.second, end.second), std::max(start.second, end.second) }, from, to, radius,
						segment.bottom, segment.top))) {
					return true;
				}
			}
		}
	}
	return false;
}

WorldMap::Point2d WorldMap::ModelWalkwayPlacement::toLocal(Point2d world) const noexcept
{
	const auto [x, z] = difference(world, origin);
	return { (x * cosine + z * sine) / scale, (-x * sine + z * cosine) / scale };
}

double WorldMap::groundHeightAt(double x, double y, const WorldModelMesh** supportingModel) const noexcept
{
	auto height = m_hasRampTerrain || !m_modelWalkways.empty() ? floorHeightAt(x, y) : 0.0;
	const WorldModelMesh* support = nullptr;
	for (const auto& model : m_modelWalkways) {
		const auto [localX, localZ] = model.toLocal({ x, y });
		for (const auto& floor : model.mesh->walkway->floors) {
			if (localZ < floor.startZ || localZ > floor.endZ) {
				continue;
			}
			const auto fraction = (localZ - floor.startZ) / (floor.endZ - floor.startZ);
			const auto halfWidth = std::lerp(floor.startHalfWidth, floor.endHalfWidth, fraction);
			if (std::abs(localX) <= halfWidth) {
				const auto localHeight = std::lerp(floor.startHeight, floor.endHeight, fraction);
				const auto modelHeight = model.baseHeight + model.scale * localHeight;
				if (modelHeight >= height) {
					height = modelHeight;
					support = model.mesh.get();
				}
			}
		}
	}
	if (supportingModel) {
		*supportingModel = support;
	}
	return height;
}

double WorldMap::floorHeightAt(double x, double y) const noexcept
{
	if (!(x >= 0.0 && y >= 0.0 && x < getMaxX() && y < getMaxY())) {
		return 0.0;
	}
	const auto u = x / getCellDx();
	const auto v = y / getCellDy();
	const auto column = static_cast<int>(u);
	const auto row = static_cast<int>(v);
	return floorHeight(blockAtCell(row, column), u - column, v - row);
}

const nu::rcade::Liquid* WorldMap::liquidAt(double x, double y) const noexcept
{
	if (!(x >= 0.0 && y >= 0.0 && x < getMaxX() && y < getMaxY())) {
		return nullptr;
	}
	const auto* block = blockAtCell(static_cast<int>(y / getCellDy()), static_cast<int>(x / getCellDx()));
	const WorldModelMesh* support = nullptr;
	if (!block || !block->floor.liquid || (groundHeightAt(x, y, &support), support)) {
		return nullptr;
	}
	return &*block->floor.liquid;
}

nu::rcade::FootstepMaterial WorldMap::floorFootstepMaterialAt(double x, double y) const noexcept
{
	if (x >= 0.0 && y >= 0.0 && x < getMaxX() && y < getMaxY()) {
		const auto row = static_cast<int>(y / getCellDy());
		const auto column = static_cast<int>(x / getCellDx());
		if (const auto* block = blockAtCell(row, column)) {
			return block->floor.footstepMaterial;
		}
	}
	return nu::rcade::FootstepMaterial::Silent;
}

std::array<double, 4> WorldMap::floorCornerHeights(int row, int column) const noexcept
{
	if (row < 0 || column < 0 || row >= getRowCount() || column >= getColCount()) {
		return {};
	}
	const auto* block = blockAtCell(row, column);
	return { floorHeight(block, 0, 0), floorHeight(block, 0, 1),
		floorHeight(block, 1, 1), floorHeight(block, 1, 0) };
}

bool WorldMap::terrainStepBlocksMovement(Point2d from, Point2d to, double radius, bool planning) const noexcept
{
	if ((!m_hasRampTerrain && m_modelWalkways.empty()) || getRowCount() == 0 || getColCount() == 0) {
		return false;
	}
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, radius);
	const auto width = static_cast<double>(getCellDx());
	const auto depth = static_cast<double>(getCellDy());
	// Going down is always possible. Going up is, as long as the ledge is low where the mover meets it.
	const auto highest = std::min(width, depth) / 8.0;
	// Both are the heights at the two ends of the edge, on either side of it.
	// Positions are across the edge and along it, the latter as a fraction.
	const auto tooHigh = [highest, planning](std::array<double, 2> before, std::array<double, 2> after,
		double edge, double fromAcross, double toAcross, double fromAlong, double toAlong) {
		const auto& mine = fromAcross < edge ? before : after;
		const auto& other = fromAcross < edge ? after : before;
		// A route enters the side of a slope only where that is easy, not where a small detour would end against it.
		const auto limit = planning && other[0] - mine[0] != other[1] - mine[1] ? highest * 0.4 : highest;
		const auto climb = [&](double along) {
			return std::lerp(other[0] - mine[0], other[1] - mine[1], std::clamp(along, 0.0, 1.0));
		};
		if ((fromAcross < edge) != (toAcross < edge)) {
			return climb(std::lerp(fromAlong, toAlong, (edge - fromAcross) / (toAcross - fromAcross))) > limit;
		}
		return std::max(climb(fromAlong), climb(toAlong)) > limit;
	};
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const auto current = floorCornerHeights(row, col);
			const auto east = floorCornerHeights(row, col + 1);
			const auto south = floorCornerHeights(row + 1, col);
			const Point2d corner{ (col + 1) * width, (row + 1) * depth };
			if (col + 1 < getColCount() && (current[3] != east[0] || current[2] != east[1])
				&& tooHigh({ current[3], current[2] }, { east[0], east[1] }, corner.first, from.first, to.first,
					from.second / depth - row, to.second / depth - row)
				&& wallBlocksPath(from, to, { corner.first, row * depth }, corner, radius)) {
				return true;
			}
			if (row + 1 < getRowCount() && (current[1] != south[0] || current[2] != south[3])
				&& tooHigh({ current[1], current[2] }, { south[0], south[3] }, corner.second, from.second, to.second,
					from.first / width - col, to.first / width - col)
				&& wallBlocksPath(from, to, { col * width, corner.second }, corner, radius)) {
				return true;
			}
		}
	}
	return false;
}

bool WorldMap::isSolidAtWorld(double x, double y) const noexcept
{
	const Point2d position{ x, y };
	return !insideWorld(*this, position)
		|| cellBlocksMovement(static_cast<int>(y / getCellDy()), static_cast<int>(x / getCellDx()),
			position, position, 0.0);
}

float WorldMap::visibleFrameInset(const Texture& texture) noexcept
{
	const auto width = texture.width(), height = texture.height();
	if (!texture.hasAlpha() || width < 8 || height < 8) {
		return 0.0f;
	}
	// The middle of the image, between the lintel and the sill.
	const auto clear = [&](uint32_t x) {
		uint32_t opaque = 0;
		const uint32_t first = height * 35 / 100, last = height * 65 / 100;
		for (auto y = first; y < last; ++y) {
			opaque += (texture.getPixel(x, y) >> 24) >= 128;
		}
		return opaque * 20 <= last - first;
	};
	uint32_t left = width / 2, right = width / 2;
	while (left > 0 && clear(left - 1)) --left;
	while (right < width && clear(right)) ++right;
	// A slit is not a passage.
	return right - left < width / 5 ? 0.0f : static_cast<float>(std::min(left, width - right)) / static_cast<float>(width);
}

bool WorldMap::frameBlocks(int row, int column, Point2d from, Point2d to, double radius) const noexcept
{
	const auto* block = blockAtCell(row, column);
	return block && block->hasAnyTransparentSpan
		&& hitsFrame(cellBounds(*this, row, column), *block, m_frameInsets, 0.0, true, from, to, radius);
}

std::optional<WorldMap::Point2d> WorldMap::stepTowardsOpening(Point2d from, Point2d to, double radius) const noexcept
{
	const auto step = std::hypot(to.first - from.first, to.second - from.second);
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, radius);
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const auto* block = blockAtCell(row, col);
			if (!block || !frameBlocks(row, col, from, to, radius)) continue;
			for (const auto& wall : block->walls) {
				const double inset = isOpening(*block, wall) ? m_frameInsets[openingTexture(*block, wall)] : 0.0;
				if (inset <= 0.0) continue;
				const auto panel = wallBounds(cellBounds(*this, row, col), wall);
				// Across the way the mover is going.
				const bool alongX = std::abs(to.second - from.second) > std::abs(to.first - from.first);
				const auto width = alongX ? panel.east - panel.west : panel.south - panel.north;
				const auto offset = alongX ? (panel.east + panel.west) / 2 - from.first
					: (panel.south + panel.north) / 2 - from.second;
				// Only a body that is partly inside the opening. Farther out the frame is a wall.
				if (std::abs(offset) > width * (0.5 - inset) + radius * 0.5) continue;
				const auto slide = std::clamp(offset, -step, step) * 0.7;
				const Point2d next = alongX ? Point2d{ from.first + slide, from.second }
					: Point2d{ from.first, from.second + slide };
				if (!blocksMovement(from, next, radius)) return next;
			}
		}
	}
	return {};
}

WorldMap::PathHeights WorldMap::bodyHeights(Point2d from) const noexcept
{
	// What is lower than a step does not stop the feet, and the head is well below a storey.
	const auto feet = groundHeightAt(from.first, from.second) + getCellDy() / 8.0;
	return { feet, feet, getCellDy() * 0.6 };
}

WorldMap::PathHeights WorldMap::sightHeights(Point2d from, Point2d to) const noexcept
{
	return { groundHeightAt(from.first, from.second) + getCellDy() * 0.5, groundHeightAt(to.first, to.second) + getCellDy() * 0.5 };
}

bool WorldMap::terrainBlocksPath(Point2d from, Point2d to, const PathHeights& heights) const noexcept
{
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, 0.0);
	// A shot that grazes the ground leaves its mark there instead of stopping in the air.
	const auto margin = getCellDy() / 16.0;
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const auto bounds = cellBounds(*this, row, col);
			const bool inside = from.first >= bounds.west && from.first <= bounds.east
				&& from.second >= bounds.north && from.second <= bounds.south;
			if (!inside && !bounds.blocksPath(from, to, 0.0)) continue;
			const auto* block = blockAtCell(row, col);
			const auto [first, last] = crossing(bounds, from, to, 0.0);
			for (const auto share : { first, last }) {
				const auto u = std::clamp((std::lerp(from.first, to.first, share) - bounds.west) / getCellDx(), 0.0, 1.0);
				const auto v = std::clamp((std::lerp(from.second, to.second, share) - bounds.north) / getCellDy(), 0.0, 1.0);
				if (floorHeight(block, u, v) > std::lerp(heights.from, heights.to, share) + margin) {
					return true;
				}
			}
		}
	}
	return false;
}

bool WorldMap::raisedPathBlocked(Point2d from, Point2d to, const PathHeights& heights, bool includeCollidingGlass) const noexcept
{
	if (!insideWorld(*this, from) || !insideWorld(*this, to) || segmentBlocksPath(from, to, 0.0, &heights)
		|| terrainBlocksPath(from, to, heights)) {
		return true;
	}
	const auto originRow = static_cast<int>(from.second / getCellDy());
	const auto originCol = static_cast<int>(from.first / getCellDx());
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, 0.0);
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const auto* block = blockAtCell(row, col);
			const auto bounds = cellBounds(*this, row, col);
			if (!block) {
				if (isSolidCellHit(row, col, m_map[row][col]) && bounds.blocksPath(from, to, 0.0)) return true;
				continue;
			}
			const bool door = block->door.enabled;
			if (door && (!block->door.blocksWhenClosed || isDoorOpenAt(row, col))) {
				if (frameBlocks(row, col, from, to, 0.0)) return true;
				continue;
			}
			const bool broken = isGlassBroken(row, col);
			for (const auto& wall : block->walls) {
				const bool stops = door || wall.kind == nu::rcade::WallSpanKind::Solid || (includeCollidingGlass && wall.collision);
				if (!stops || (wall.glass && broken) || (row == originRow && col == originCol && !wall.footprint)) continue;
				const auto panel = wallBounds(bounds, wall);
				if (panel.blocksPath(from, to, 0.0) && meets(heights, panel, from, to, 0.0, wall.bottom, wall.top)) {
					return true;
				}
			}
		}
	}
	return false;
}

bool WorldMap::cellBlocksMovement(int row, int column, Point2d from, Point2d to, double radius, const PathHeights* heights) const noexcept
{
	const auto* block = blockAtCell(row, column);
	const auto bounds = cellBounds(*this, row, column);
	if (!block) {
		return MapCell::hasSolidWall(m_map[row][column]) && bounds.blocksPath(from, to, radius);
	}
	const bool door = block->door.enabled;
	if (door ? !block->door.blocksWhenClosed || isDoorOpenAt(row, column) : !block->hasAnyCollidingSpan) {
		// A wall above the first storey only counts where the floors are raised.
		if (door || !heights || frameBlocks(row, column, from, to, radius)) {
			return frameBlocks(row, column, from, to, radius);
		}
	}
	if (!block->hasBoundedWalls && !heights) {
		return bounds.blocksPath(from, to, radius);
	}
	return std::any_of(block->walls.begin(), block->walls.end(), [&](const auto& wall) {
		const auto panel = wallBounds(bounds, wall);
		return (door || (wall.collision && (heights || wall.bottom < static_cast<int32_t>(getCellDy()))))
			&& panel.blocksPath(from, to, radius)
			&& (!heights || door || meets(*heights, panel, from, to, radius, wall.bottom, wall.top));
	});
}

bool WorldMap::usesModelTexture(MapCell::TextureResourceKey key) const noexcept
{
	const auto uses = [key](const std::shared_ptr<const WorldModelMesh>& mesh) {
		return mesh && (mesh->textureKey == key || (mesh->material && (mesh->material->metallicRoughnessTexture == key
			|| mesh->material->normalTexture == key || mesh->material->emissiveTexture == key
			|| (mesh->material->instruments && mesh->material->instruments->partsTexture == key))));
	};
	return key != 0 && (std::any_of(m_models.begin(), m_models.end(), [&](const auto& model) { return uses(model.mesh); })
		|| std::any_of(m_spriteModels.begin(), m_spriteModels.end(), [&](const auto& entry) {
			const auto& model = *entry.second;
			return uses(model.mesh) || std::any_of(model.fragments.begin(), model.fragments.end(),
				[&](const auto& fragment) { return uses(fragment.mesh); })
				|| std::any_of(model.animations.begin(), model.animations.end(), [&](const auto& clip) {
					return std::any_of(clip.second.begin(), clip.second.end(), uses);
				});
		}));
}

void WorldMap::setModels(std::vector<WorldModel> models)
{
	std::vector<ModelCollisionBounds> solidBounds;
	std::vector<ModelWalkwayPlacement> walkways;
	for (const auto& model : models) {
		if (!model.collision || model.mesh->indices.empty()) {
			continue;
		}
		const auto yaw = std::remainder(model.yawDegrees, 360.0) * std::numbers::pi / 180.0;
		if (model.mesh->walkway) {
			float highest = 0.0f;
			for (const auto& vertex : model.mesh->vertices) {
				highest = std::max(highest, vertex.position[1]);
			}
			walkways.push_back({ model.mesh, { model.x, model.y }, std::cos(yaw), std::sin(yaw),
				model.height, modelBaseHeight(model), modelBaseHeight(model) + model.height * highest });
			continue;
		}
		const auto pointAt = [&model](std::uint32_t index) -> Point2d {
			const auto& position = model.mesh->vertices[index].position;
			return { position[0] * model.height, position[2] * model.height };
		};
		auto minimum = pointAt(model.mesh->indices.front());
		auto maximum = minimum;
		double top = 0.0, bottom = std::numeric_limits<double>::max();
		for (const auto index : model.mesh->indices) {
			const auto [x, y] = pointAt(index);
			minimum.first = std::min(minimum.first, x);
			minimum.second = std::min(minimum.second, y);
			maximum.first = std::max(maximum.first, x);
			maximum.second = std::max(maximum.second, y);
			const auto height = static_cast<double>(model.mesh->vertices[index].position[1]) * model.height;
			top = std::max(top, height);
			bottom = std::min(bottom, height);
		}
		solidBounds.push_back({ { model.x, model.y }, minimum, maximum, std::cos(yaw), std::sin(yaw), top + model.elevation,
			modelBaseHeight(model) + bottom, top - bottom,
			std::hypot(std::max(-minimum.first, maximum.first), std::max(-minimum.second, maximum.second)) });
	}
	m_crushables.clear();
	const auto placed = models.size();
	for (std::size_t index = 0; index < placed; ++index) {
		if (!models[index].crushed || models[index].mesh->vertices.empty()) {
			continue;
		}
		const auto& model = models[index];
		constexpr auto far = std::numeric_limits<double>::max();
		Crushable object{ index, models.size(), { far, far }, { -far, -far }, std::nullopt };
		for (const auto& vertex : model.mesh->vertices) {
			const auto x = vertex.position[0] * model.height;
			const auto y = vertex.position[2] * model.height;
			object.minimum = { std::min(object.minimum.first, x), std::min(object.minimum.second, y) };
			object.maximum = { std::max(object.maximum.first, x), std::max(object.maximum.second, y) };
		}
		auto remains = model;
		remains.mesh = std::exchange(remains.crushed, nullptr);
		remains.collision = false;
		remains.elevation -= Crushable::kBuriedCells * getCellDy();
		models.push_back(std::move(remains));
		m_crushables.push_back(object);
	}
	m_models = std::move(models);
	m_solidModelBounds = std::move(solidBounds);
	m_modelWalkways = std::move(walkways);
}

bool WorldMap::isCrushed(std::size_t model) const noexcept
{
	return std::any_of(m_crushables.begin(), m_crushables.end(),
		[model](const Crushable& object) { return object.model == model && object.seconds; });
}

bool WorldMap::standsOn(const Crushable& object, Point2d point, double radius) const noexcept
{
	const auto& model = m_models[object.model];
	const auto yaw = std::remainder(model.yawDegrees, 360.0) * std::numbers::pi / 180.0;
	const auto cs = std::cos(yaw), sn = std::sin(yaw);
	const auto dx = point.first - model.x, dy = point.second - model.y;
	const auto x = dx * cs + dy * sn, y = dy * cs - dx * sn;
	return std::hypot(x - std::clamp(x, object.minimum.first, object.maximum.first),
		y - std::clamp(y, object.minimum.second, object.maximum.second)) <= radius;
}

void WorldMap::crush(std::size_t crushable, double secondsAgo) noexcept
{
	if (crushable < m_crushables.size() && !m_crushables[crushable].seconds) {
		m_crushables[crushable].seconds = secondsAgo;
	}
}

void WorldMap::advanceCrushed(double seconds) noexcept
{
	for (auto& object : m_crushables) {
		if (object.seconds) {
			*object.seconds = std::min(*object.seconds + seconds, Crushable::kFoldSeconds + Crushable::kSettleSeconds);
		}
	}
}

bool WorldMap::objectBlocksMovement(Point2d from, Point2d to, double radius, double minimumTop, const PathHeights* heights) const noexcept
{
	for (const auto& column : m_columns) {
		const Point2d center{ column.x, column.y };
		if (column.collision && wallBlocksPath(from, to, center, center, column.radius + radius)) {
			return true;
		}
	}
	for (const auto& model : m_modelWalkways) {
		const auto localFrom = model.toLocal(from);
		const auto localTo = model.toLocal(to);
		for (const auto& wall : model.mesh->walkway->walls) {
			const CellBounds bounds{ std::min(wall.fromX, wall.toX), std::max(wall.fromX, wall.toX),
				std::min(wall.fromZ, wall.toZ), std::max(wall.fromZ, wall.toZ) };
			if (wallBlocksPath(localFrom, localTo, { wall.fromX, wall.fromZ }, { wall.toX, wall.toZ }, radius / model.scale)
				&& (!heights || meets(*heights, bounds, localFrom, localTo, radius / model.scale, model.baseHeight, model.topHeight))) {
				return true;
			}
		}
	}
	for (const auto& model : m_solidModelBounds) {
		if (model.top < minimumTop) {
			continue;
		}
		// Most objects are nowhere near the path.
		const auto margin = model.reach + radius;
		if (std::max(from.first, to.first) < model.origin.first - margin || std::min(from.first, to.first) > model.origin.first + margin
			|| std::max(from.second, to.second) < model.origin.second - margin
			|| std::min(from.second, to.second) > model.origin.second + margin) {
			continue;
		}
		const auto local = [&model](Point2d point) -> Point2d {
			const auto [x, y] = difference(point, model.origin);
			return { x * model.cosine + y * model.sine, -x * model.sine + y * model.cosine };
		};
		const CellBounds bounds{ model.minimum.first, model.maximum.first, model.minimum.second, model.maximum.second };
		if (modelBoundsBlockPath(bounds, local(from), local(to), radius)
			&& (!heights || meets(*heights, bounds, local(from), local(to), radius, model.bottom, model.bottom + model.height))) {
			return true;
		}
	}
	return false;
}

bool WorldMap::blocksMovement(Point2d from, Point2d to, double radius, DoorPolicy policy) const noexcept
{
	if (!insideWorld(*this, from) || !insideWorld(*this, to, radius)) {
		return true;
	}
	const auto body = m_hasRampTerrain ? bodyHeights(from) : PathHeights{};
	const auto* heights = m_hasRampTerrain ? &body : nullptr;
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, radius);
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			if (policy != DoorPolicy::Current) {
				const auto* block = blockAtCell(row, col);
				if (block && block->door.enabled) {
					if (policy != DoorPolicy::PlanRoute && block->hasAnyTransparentSpan
						&& hitsFrame(cellBounds(*this, row, col), *block, m_frameInsets, 0.26, false, from, to, radius)) return true;
					if (policy != DoorPolicy::GuideStep && (block->door.requiredKey.empty()
						|| doorKeyringContains(m_doorKeyring, block->door.requiredKey))) continue;
				}
			}
			if (cellBlocksMovement(row, col, from, to, radius, heights)) {
				return true;
			}
		}
	}
	return segmentBlocksPath(from, to, radius, heights)
		|| objectBlocksMovement(from, to, radius, 0.0, heights)
		|| terrainStepBlocksMovement(from, to, radius, policy == DoorPolicy::PlanRoute || policy == DoorPolicy::GuidePlan);
}

double WorldMap::actorSoundGain(Point2d listener, Point2d source, ActorSound kind) const noexcept
{
	const double rangeCells = kind == ActorSound::Shot ? 28.0 : 4.0;
	const auto distance = std::hypot((source.first - listener.first) / getCellDx(),
		(source.second - listener.second) / getCellDy());
	if (distance >= rangeCells || blocksDirectPath(listener, source, true)) {
		return 0.0;
	}
	const auto proximity = 1.0 - distance / rangeCells;
	return kind == ActorSound::Speech ? proximity : proximity * proximity;
}

bool WorldMap::blocksAttack(Point2d from, Point2d to) const noexcept
{
	// A solid pane can be see-through. Include the same physical scenery as movement,
	// except furniture lower than the eyes: shots pass over a desk.
	if (m_hasRampTerrain) {
		const auto heights = sightHeights(from, to);
		return raisedPathBlocked(from, to, heights, true) || objectBlocksMovement(from, to, 0.0, 0.0, &heights);
	}
	return blocksDirectPath(from, to, true) || objectBlocksMovement(from, to, 0.0, getCellDy() * 0.5);
}

bool WorldMap::blocksShot(Point2d from, Point2d to, double height) const noexcept
{
	return blocksShot(from, to, height, height);
}

bool WorldMap::blocksShot(Point2d from, Point2d to, double fromHeight, double toHeight) const noexcept
{
	if (m_hasRampTerrain) {
		const PathHeights heights{ fromHeight, toHeight };
		return raisedPathBlocked(from, to, heights, true) || objectBlocksMovement(from, to, 0.0, 0.0, &heights);
	}
	return blocksDirectPath(from, to, true, toHeight) || objectBlocksMovement(from, to, 0.0, getCellDy() * 0.5);
}

bool WorldMap::structureBlocksShot(Point2d from, Point2d to, double fromHeight, double toHeight) const noexcept
{
	const bool walls = m_hasRampTerrain ? raisedPathBlocked(from, to, { fromHeight, toHeight }, true)
		: blocksDirectPath(from, to, true, toHeight);
	return walls || std::any_of(m_columns.begin(), m_columns.end(), [&](const auto& column) {
		const Point2d center{ column.x, column.y };
		return column.collision && wallBlocksPath(from, to, center, center, column.radius);
	});
}

std::optional<WorldMap::Pane> WorldMap::paneOf(int row, int column) const noexcept
{
	const auto* block = blockAtCell(row, column);
	if (!block || !block->hasAnyTransparentSpan || block->door.enabled) {
		return {};
	}
	for (const auto& wall : block->walls) {
		if (wall.glass && wall.collision && wall.kind == nu::rcade::WallSpanKind::Transparent) {
			const auto [west, east, north, south] = wallBounds(cellBounds(*this, row, column), wall);
			return Pane{ row, column, west, east, north, south,
				static_cast<double>(wall.bottom), static_cast<double>(wall.top) };
		}
	}
	return {};
}

std::optional<WorldMap::Pane> WorldMap::glassAt(Point2d point, double height) const noexcept
{
	const auto row = static_cast<int>(std::floor(point.second / getCellDy()));
	const auto column = static_cast<int>(std::floor(point.first / getCellDx()));
	auto pane = paneOf(row, column);
	const auto margin = getCellDx() * 0.01;
	if (!pane || isGlassBroken(row, column) || height < pane->bottom || height > pane->top
		|| point.first < pane->west - margin || point.first > pane->east + margin
		|| point.second < pane->north - margin || point.second > pane->south + margin) {
		return {};
	}
	return pane;
}

bool WorldMap::breakGlass(int row, int column)
{
	const auto pane = paneOf(row, column);
	if (!pane || isGlassBroken(row, column)) {
		return false;
	}
	// Without a sill the opening would become a way through.
	const auto& walls = blockAtCell(row, column)->walls;
	if (std::none_of(walls.begin(), walls.end(), [&](const auto& wall) {
			return wall.collision && wall.kind == nu::rcade::WallSpanKind::Solid
				&& wall.top <= pane->bottom && wall.top - wall.bottom >= getCellDy() * 0.15;
		})) {
		return false;
	}
	m_brokenGlass.push_back(*pane);
	return true;
}

bool WorldMap::isGlassBroken(int row, int column) const noexcept
{
	return std::any_of(m_brokenGlass.begin(), m_brokenGlass.end(),
		[&](const Pane& pane) { return pane.row == row && pane.column == column; });
}

bool WorldMap::blocksLineOfSight(Point2d from, Point2d to) const noexcept
{
	return blocksDirectPath(from, to, false);
}

bool WorldMap::blocksDirectPath(Point2d from, Point2d to, bool includeCollidingGlass, std::optional<double> height) const noexcept
{
	if (m_hasRampTerrain) {
		return raisedPathBlocked(from, to, height ? PathHeights{ *height, *height } : sightHeights(from, to), includeCollidingGlass);
	}
	if (!insideWorld(*this, from) || !insideWorld(*this, to) || solidWallSegmentBlocks(from, to)) {
		return true;
	}
	const auto originRow = static_cast<int>(from.second / getCellDy());
	const auto originCol = static_cast<int>(from.first / getCellDx());
	const auto [firstCol, lastCol, firstRow, lastRow] = sweptCellRange(*this, from, to, 0.0);
	for (int row = firstRow; row <= lastRow; ++row) {
		for (int col = firstCol; col <= lastCol; ++col) {
			const bool broken = !m_brokenGlass.empty() && isGlassBroken(row, col);
			if (broken || (height && paneOf(row, col))) {
				// Only the parts of the wall at the height of the shot, or of the eyes.
				const auto level = height.value_or(getCellDy() * 0.5);
				const auto bounds = cellBounds(*this, row, col);
				for (const auto& wall : blockAtCell(row, col)->walls) {
					if (level >= wall.bottom && level <= wall.top && !(wall.glass && broken)
						&& (wall.kind == nu::rcade::WallSpanKind::Solid || (includeCollidingGlass && wall.collision))
						&& wallBounds(bounds, wall).blocksPath(from, to, 0.0)) {
						return true;
					}
				}
				continue;
			}
			if (includeCollidingGlass && cellBlocksMovement(row, col, from, to, 0.0)) {
				return true;
			}
			const bool originCell = row == originRow && col == originCol;
			const auto* block = blockAtCell(row, col);
			if (block && block->hasBoundedWalls) {
				const bool door = block->door.enabled;
				if (door && (!block->door.blocksWhenClosed || isDoorOpenAt(row, col))) {
					if (frameBlocks(row, col, from, to, 0.0)) return true;
					continue;
				}
				const auto bounds = cellBounds(*this, row, col);
				for (const auto& wall : block->walls) {
					if ((door || wall.kind == nu::rcade::WallSpanKind::Solid) && (!originCell || wall.footprint)
						&& wallBounds(bounds, wall).blocksPath(from, to, 0.0)) {
						return true;
					}
				}
				continue;
			}
			if (block && block->door.enabled && (!block->door.blocksWhenClosed || isDoorOpenAt(row, col))
				&& frameBlocks(row, col, from, to, 0.0)) {
				return true;
			}
			if (originCell) {
				continue;
			}
			const bool opaque = block && block->door.enabled
				? block->door.blocksWhenClosed && !isDoorOpenAt(row, col)
				: isSolidCellHit(row, col, m_map[row][col]);
			if (opaque && cellBounds(*this, row, col).blocksPath(from, to, 0.0)) {
				return true;
			}
		}
	}
	return false;
}

bool WorldMap::isSolidCellHit(int row, int column, Cell cell) const noexcept
{
	if (row < 0 || column < 0 || row >= getRowCount() || column >= getColCount()) {
		return true;
	}

	if (MapCell::hasAnyWall(cell)) {
		return MapCell::hasSolidWall(cell);
	}

	const auto* block = blockAtCell(row, column);
	if (block != nullptr) {
		return block->hasAnySolidSpan;
	}

	return false;
}


/* -------------------------------------------------------------------------- */

bool WorldMap::isDoorOpenAt(int row, int column) const noexcept
{
	return doorOpenAmountAt(row, column) >= 0.98;
}


/* -------------------------------------------------------------------------- */

double WorldMap::doorOpenAmountAt(int row, int column) const noexcept
{
	if (row < 0
		|| column < 0
		|| row >= static_cast<int>(m_doorStates.size())
		|| column >= static_cast<int>(m_doorStates[row].size())) {
		return 0.0;
	}

	return m_doorStates[row][column].openAmount;
}


/* -------------------------------------------------------------------------- */

WorldMap::TextureLayer WorldMap::textureLayerForWallSpanAt(
	int row,
	int column,
	const nu::rcade::WallSpan& span,
	nu::rcade::WallFace face,
	bool internalWall) const noexcept
{
	TextureLayer layer;

	const auto faceIndex = static_cast<std::size_t>(face);
	if (faceIndex < span.facesEnabled.size() && !span.facesEnabled[faceIndex]) {
		return layer;
	}
	if (span.glass && isGlassBroken(row, column)) {
		layer.base = MapCell::TRANSPARENT_TEXTURE_KEY;
		return layer;
	}

	if (internalWall && span.interiorTextureKey != 0) {
		layer.base = span.interiorTextureKey;
		return layer;
	}

	const auto faceOverride = faceIndex < span.faceTextureKeys.size()
		? span.faceTextureKeys[faceIndex]
		: MapCell::TextureKey(0);
	const auto* block = blockAtCell(row, column);
	const auto animatedOverlay = animatedTextureForFace(
		span.overlayAnimations,
		face,
		m_dynamicTextureTimeSeconds);
	if (block != nullptr) {
		layer.overlay = animatedOverlay != 0
			? animatedOverlay
			: lockedDoorOverlayTexture(block->door, m_doorKeyring);
	}
	else {
		layer.overlay = animatedOverlay;
	}

	const auto animatedBase = animatedTextureForFace(
		span.baseAnimations,
		face,
		m_dynamicTextureTimeSeconds);
	if (animatedBase != 0) {
		layer.base = animatedBase;
		return layer;
	}

	// A per-face texture override always wins so the visual is identical
	// from any side. To keep a face animated by the door, simply leave its
	// override unset.
	if (faceOverride != 0) {
		layer.base = faceOverride;
		return layer;
	}

	if (block != nullptr
		&& block->door.enabled
		&& !block->door.animationTextureKeys.empty()) {
		const auto amount = std::max(0.0, std::min(1.0, doorOpenAmountAt(row, column)));
		const auto frameCount = block->door.animationTextureKeys.size();
		auto frameIndex = static_cast<size_t>(
			std::round(amount * static_cast<double>(frameCount - 1)));
		if (frameIndex >= frameCount) {
			frameIndex = frameCount - 1;
		}

		const auto textureKey = block->door.animationTextureKeys[frameIndex];
		if (textureKey != 0) {
			layer.base = textureKey;
			return layer;
		}
	}

	layer.base = span.textureKey;
	return layer;
}


/* -------------------------------------------------------------------------- */

void WorldMap::advanceDynamicTextures(double deltaSeconds) noexcept
{
	if (deltaSeconds <= 0.0) {
		return;
	}

	m_dynamicTextureTimeSeconds += deltaSeconds;
	if (m_dynamicTextureTimeSeconds > 86400.0) {
		m_dynamicTextureTimeSeconds = std::fmod(m_dynamicTextureTimeSeconds, 86400.0);
	}
}


/* -------------------------------------------------------------------------- */

MapCell::TextureKey WorldMap::textureForWallSpanAt(
	int row,
	int column,
	const nu::rcade::WallSpan& span,
	nu::rcade::WallFace face,
	bool internalWall) const noexcept
{
	return textureLayerForWallSpanAt(
		row,
		column,
		span,
		face,
		internalWall).base;
}


/* -------------------------------------------------------------------------- */

WorldMap::TextureLayer WorldMap::transparentWallTextureLayerAt(
	int row,
	int column,
	MapCell::TextureKey fallback,
	nu::rcade::WallFace face,
	bool internalWall) const noexcept
{
	const auto* block = blockAtCell(row, column);
	if (block == nullptr) {
		return { fallback, 0 };
	}

	for (const auto& span : block->walls) {
		if (span.kind == nu::rcade::WallSpanKind::Transparent) {
			return textureLayerForWallSpanAt(row, column, span, face, internalWall);
		}
	}

	return { fallback, 0 };
}


/* -------------------------------------------------------------------------- */

MapCell::TextureKey WorldMap::transparentWallTextureAt(
	int row,
	int column,
	MapCell::TextureKey fallback,
	nu::rcade::WallFace face,
	bool internalWall) const noexcept
{
	return transparentWallTextureLayerAt(
		row,
		column,
		fallback,
		face,
		internalWall).base;
}


/* -------------------------------------------------------------------------- */

std::pair<int, int> WorldMap::doorCellOf(const WorldModel& leaf) const noexcept
{
	return leaf.doorCell.value_or(std::pair{ static_cast<int>(std::floor(leaf.y / getCellDy())),
		static_cast<int>(std::floor(leaf.x / getCellDx())) });
}


/* -------------------------------------------------------------------------- */

double WorldMap::leafAngle(const WorldModel& leaf) const noexcept
{
	const auto [row, column] = doorCellOf(leaf);
	const auto open = doorOpenAmountAt(row, column);
	if (leaf.swingDegrees == 0.0 || open <= 0.0) {
		return 0.0;
	}
	const auto push = leaf.swingsOneWay ? 1.0 : m_doorStates[row][column].push;
	return leaf.swingDegrees * push * open * open * (3.0 - 2.0 * open);
}


/* -------------------------------------------------------------------------- */

void WorldMap::updateDoors(
	double playerX,
	double playerY,
	const std::vector<Point2d>& actorPositions,
	double deltaSeconds,
	std::vector<DoorEvent>* events) noexcept
{
	if (!m_hasBlockIds || deltaSeconds <= 0.0) {
		return;
	}

	const auto cellSize =
		(static_cast<double>(getCellDx()) + static_cast<double>(getCellDy())) * 0.5;

	for (int row = 0; row < getRowCount(); ++row) {
		for (int column = 0; column < getColCount(); ++column) {
			const auto* block = blockAtCell(row, column);
			if (block == nullptr || !block->door.enabled) {
				continue;
			}

			if (row >= static_cast<int>(m_doorStates.size())
				|| column >= static_cast<int>(m_doorStates[row].size())) {
				continue;
			}

			const auto triggerDistance = std::max(0.0, block->door.triggerDistanceCells) * cellSize;
			const auto doorX = (static_cast<double>(column) + 0.5) * getCellDx();
			const auto doorY = (static_cast<double>(row) + 0.5) * getCellDy();

			const auto checkNear = [&](double x, double y) noexcept {
				const auto dx = x - doorX;
				const auto dy = y - doorY;
				return std::sqrt(dx * dx + dy * dy) <= triggerDistance;
				};
			const auto playerIsNear = checkNear(playerX, playerY);
			auto isNear = false;
			Point2d opener{ playerX, playerY };

			if (!block->door.requiredKey.empty()) {
				isNear = playerIsNear
					&& doorKeyringContains(m_doorKeyring, block->door.requiredKey);
			}
			else {
				isNear = playerIsNear;
				for (const auto& actor : actorPositions) {
					if (!isNear && checkNear(actor.first, actor.second)) {
						isNear = true;
						opener = actor;
					}
					if (isNear) {
						break;
					}
				}
			}

			auto& state = m_doorStates[row][column];
			const auto openTime = std::max(0.01, block->door.openTimeSeconds);
			const auto previousOpenAmount = state.openAmount;
			if (isNear) {
				if (previousOpenAmount <= 0.0) {
					// The leaves swing away from whoever pushes them.
					const auto* panel = !block->walls.empty() && block->walls.front().footprint
						? &*block->walls.front().footprint : nullptr;
					const bool alongX = !panel || panel->maxX - panel->minX >= panel->maxZ - panel->minZ;
					state.push = (alongX ? opener.second >= doorY : opener.first >= doorX) ? 1.0 : -1.0;
				}
				state.closeDelay = std::max(0.0, block->door.closeDelaySeconds);
				state.openAmount = std::min(1.0, state.openAmount + deltaSeconds / openTime);
				if (events != nullptr
					&& previousOpenAmount <= 0.0
					&& state.openAmount > 0.0) {
					events->push_back({
						DoorEvent::Type::OpeningStarted,
						row,
						column,
						blockIdAt(row, column)
						});
				}
			}
			else if (state.closeDelay > 0.0) {
				state.closeDelay = std::max(0.0, state.closeDelay - deltaSeconds);
			}
			else {
				state.openAmount = std::max(0.0, state.openAmount - deltaSeconds / openTime);
			}
		}
	}
}


/* -------------------------------------------------------------------------- */

void WorldMap::forceDoorClosingAt(int row, int column, double deltaSeconds) noexcept
{
	if (!m_hasBlockIds || deltaSeconds <= 0.0) {
		return;
	}

	if (row < 0
		|| column < 0
		|| row >= static_cast<int>(m_doorStates.size())
		|| column >= static_cast<int>(m_doorStates[row].size())) {
		return;
	}

	const auto* block = blockAtCell(row, column);
	if (block == nullptr || !block->door.enabled) {
		return;
	}

	const auto openTime = std::max(0.01, block->door.openTimeSeconds);
	auto& state = m_doorStates[row][column];
	state.closeDelay = 0.0;
	state.openAmount =
		std::max(0.0, state.openAmount - 2.0 * deltaSeconds / openTime);
}


/* -------------------------------------------------------------------------- */

void WorldMap::forceDoorOpenAt(int row, int column) noexcept
{
	if (!m_hasBlockIds) {
		return;
	}

	if (row < 0
		|| column < 0
		|| row >= static_cast<int>(m_doorStates.size())
		|| column >= static_cast<int>(m_doorStates[row].size())) {
		return;
	}

	const auto* block = blockAtCell(row, column);
	if (block == nullptr || !block->door.enabled) {
		return;
	}

	auto& state = m_doorStates[row][column];
	state.openAmount = 1.0;
	state.closeDelay = std::max(0.0, block->door.closeDelaySeconds);
}
