// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#include "RaycastEngine.h"
#include "SpriteProjection.h"
#include "ViewWeapon.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <future>
#include <thread>
#include <utility>
#include <vector>

namespace {

// Run fn(begin, end) over a [0, total) column range, split into one chunk per
// hardware thread. Columns are rendered independently (each writes only its own
// framebuffer column and its own per-column depth indices), so the partition is
// race-free and the result is identical to the serial version regardless of
// scheduling. std::async(launch::async) reuses the platform thread pool on
// MSVC, avoiding raw per-frame thread creation.
template <typename Fn>
void parallelColumns(int total, Fn&& fn)
{
    if (total <= 1) {
        fn(0, total);
        return;
    }

    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) {
        hw = 1;
    }

    int chunks = static_cast<int>(
        std::min<unsigned>(hw, static_cast<unsigned>(total)));
    if (chunks <= 1) {
        fn(0, total);
        return;
    }

    const int per = (total + chunks - 1) / chunks;
    std::vector<std::future<void>> futures;
    futures.reserve(static_cast<size_t>(chunks - 1));

    // Launch every chunk except the first asynchronously, then run the first
    // chunk on the calling thread instead of leaving it blocked in get().
    for (int c = 1; c < chunks; ++c) {
        const int begin = c * per;
        if (begin >= total) {
            break;
        }
        const int end = std::min(total, begin + per);
        futures.push_back(std::async(
            std::launch::async,
            [&fn, begin, end]() { fn(begin, end); }));
    }

    fn(0, std::min(total, per));

    for (auto& future : futures) {
        future.get();
    }
}

} // namespace


/* -------------------------------------------------------------------------- */
// RAYCAST ENGINE
/* -------------------------------------------------------------------------- */

static const Color TRANSP_COLOR = makeColor(0, 0, 0);
static const double POSITIVE_INFINITY = 1000000.0;
static const double PI = 3.14159265358979323846;

static bool sameRgb(Color lhs, Color rhs) noexcept
{
	return colorRed(lhs) == colorRed(rhs)
		&& colorGreen(lhs) == colorGreen(rhs)
		&& colorBlue(lhs) == colorBlue(rhs);
}

static bool isTransparentTexturePixel(
	const Texture& texture,
	Color color,
	Color transparentColor) noexcept
{
	if (texture.hasAlpha()) {
		return colorAlpha(color) == 0;
	}

	return sameRgb(color, transparentColor);
}

static Color withAlpha(Color color, uint8_t alpha) noexcept
{
	return (color & 0x00ffffffu) | (static_cast<Color>(alpha) << 24);
}

static Color shadeWorldColor(Color color, double factor) noexcept
{
	const auto clampedFactor = std::clamp(factor, 0.0, 2.0);
	return withAlpha(
		makeColor(
			std::min(255.0, colorRed(color) * clampedFactor),
			std::min(255.0, colorGreen(color) * clampedFactor),
			std::min(255.0, colorBlue(color) * clampedFactor)),
		colorAlpha(color));
}

static Color alphaBlendOver(Color base, Color overlay, uint8_t alpha) noexcept
{
	const auto inverseAlpha = 255 - static_cast<int>(alpha);
	return withAlpha(
		makeColor(
			(static_cast<int>(colorRed(overlay)) * alpha
				+ static_cast<int>(colorRed(base)) * inverseAlpha) / 255,
			(static_cast<int>(colorGreen(overlay)) * alpha
				+ static_cast<int>(colorGreen(base)) * inverseAlpha) / 255,
			(static_cast<int>(colorBlue(overlay)) * alpha
				+ static_cast<int>(colorBlue(base)) * inverseAlpha) / 255),
		255);
}

// Images larger than a cell still cover exactly one cell.
static Color panelPixel(const Texture& texture, int x, int y, int cellDx, int cellDy) noexcept
{
	const auto fit = [](int position, int cell, uint32_t size) {
		const auto offset = static_cast<uint32_t>(position % cell);
		return size > static_cast<uint32_t>(cell) ? offset * size / static_cast<uint32_t>(cell) : offset;
	};
	return texture.getPixel(fit(x, cellDx, texture.width()), fit(y, cellDy, texture.height()));
}

static Color overlayWallPixel(
	Color base,
	const Texture* overlayTexture,
	int xSrc,
	int ySrc,
	bool baseIsTransparent = false,
	bool* becameOpaque = nullptr) noexcept
{
	if (becameOpaque != nullptr) {
		*becameOpaque = false;
	}

	if (overlayTexture == nullptr
		|| overlayTexture->empty()
		|| overlayTexture->width() == 0
		|| overlayTexture->height() == 0) {
		return base;
	}

	const auto overlayX = static_cast<uint32_t>(
		xSrc >= 0 ? xSrc : 0) % overlayTexture->width();
	const auto overlayY = static_cast<uint32_t>(
		ySrc >= 0 ? ySrc : 0) % overlayTexture->height();
	const auto overlay = overlayTexture->getPixel(overlayX, overlayY);
	const auto alpha = overlayTexture->hasAlpha()
		? colorAlpha(overlay)
		: uint8_t(255);
	if (alpha == 0) {
		return base;
	}

	if (becameOpaque != nullptr) {
		*becameOpaque = true;
	}

	if (baseIsTransparent) {
		return withAlpha(
			makeColor(colorRed(overlay), colorGreen(overlay), colorBlue(overlay)),
			alpha);
	}

	return alpha == 255
		? withAlpha(
			makeColor(colorRed(overlay), colorGreen(overlay), colorBlue(overlay)),
			255)
		: alphaBlendOver(base, overlay, alpha);
}

static nu::rcade::WallFace wallFaceForHit(
	const Player& player,
	int ray,
	bool vertical,
	bool internalWall) noexcept
{
	auto face = vertical
		? (ray >= player.deg90() && ray < player.deg270()
			? nu::rcade::WallFace::East
			: nu::rcade::WallFace::West)
		: (ray >= player.deg180() && ray < player.deg360()
			? nu::rcade::WallFace::South
			: nu::rcade::WallFace::North);

	if (!internalWall) {
		return face;
	}

	switch (face) {
	case nu::rcade::WallFace::North:
		return nu::rcade::WallFace::South;
	case nu::rcade::WallFace::South:
		return nu::rcade::WallFace::North;
	case nu::rcade::WallFace::East:
		return nu::rcade::WallFace::West;
	case nu::rcade::WallFace::West:
	default:
		return nu::rcade::WallFace::East;
	}
}

// The wall texture column is derived from the world X/Y of the hit, which runs in
// a fixed direction regardless of which side of the wall is being viewed. Without
// correction the two opposing faces sample the column in opposite screen order, so
// asymmetric textures (e.g. text) come out mirrored on half of the orientations.
// Mirror the column for the viewing direction that needs it, keyed purely on the
// ray direction so it is correct for inner faces too.
static bool shouldMirrorWallColumn(const Player& player, int relRay, bool vertical) noexcept
{
	if (vertical) {
		// Viewing an east-facing side (ray heading -X).
		return relRay >= player.deg90() && relRay < player.deg270();
	}

	// Viewing a north-facing side (ray heading +Y).
	return relRay < player.deg180();
}

static bool rayExitsMapAtTransparentHit(
	const WorldMap& map,
	const Player& player,
	int ray,
	bool vertical,
	const Point2d& point) noexcept
{
	constexpr double epsilon = 0.001;
	if (vertical) {
		const auto headingWest = ray >= player.deg90() && ray < player.deg270();
		return headingWest
			? point.first <= epsilon
			: point.first >= static_cast<double>(map.getMaxX()) - epsilon;
	}

	const auto headingNorth = ray >= player.deg180() && ray < player.deg360();
	return headingNorth
		? point.second <= epsilon
		: point.second >= static_cast<double>(map.getMaxY()) - epsilon;
}

/* -------------------------------------------------------------------------- */

void RaycastEngine::horzint1st(
	const Player& camera,
	const WorldMap& wMap,
	int ray,
	const double& M1,
	Point2d& point) const noexcept
{
	const double xp = camera.getX();
	const double yp = camera.getY();
	const double row = camera.getRow(wMap.getCellDy());

	double yi = ray >= camera.deg180() && ray < camera.deg360() ?
		row * wMap.getCellDy() :
		(row + 1) * wMap.getCellDy();

	double xi = M1 * (yi - yp) + xp;

	point.first = xi;
	point.second = yi;
}


/* -------------------------------------------------------------------------- */

void RaycastEngine::vertint1st(
	const Player& camera,
	const WorldMap& wMap,
	int ray,
	const double& M,
	Point2d& point) const noexcept
{
	const double xp = camera.getX();
	const double yp = camera.getY();
	const double column = camera.getCol(wMap.getCellDx());

	const double xi = ray >= camera.deg90() && ray < camera.deg270() ?
		column * wMap.getCellDx() :
		(column + 1) * wMap.getCellDx();

	const double yi = M * (xi - xp) + yp;

	point.first = xi;
	point.second = yi;
}


/* -------------------------------------------------------------------------- */

void
RaycastEngine::
vertint(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& firstInt,
	int ray,
	const double& M,
	Point2d& point) const noexcept
{
	double xi, yi;

	if (ray >= camera.deg90() && ray < camera.deg270()) {
		yi = firstInt.second - M * wMap.getCellDx();
		xi = firstInt.first - wMap.getCellDx();
	}
	else {
		yi = firstInt.second + M * wMap.getCellDx();
		xi = firstInt.first + wMap.getCellDx();
	}

	point.first = xi;
	point.second = yi;
}


/* -------------------------------------------------------------------------- */

void
RaycastEngine::
horzint(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& firstInt,
	int ray,
	const double& M1,
	Point2d& point) const noexcept
{
	double xi, yi;

	if (ray >= camera.deg180() && ray < camera.deg360()) {
		xi = firstInt.first - M1 * wMap.getCellDy();
		yi = firstInt.second - wMap.getCellDy();
	}
	else {
		xi = firstInt.first + M1 * wMap.getCellDy();
		yi = firstInt.second + wMap.getCellDy();
	}

	point.first = xi;
	point.second = yi;
}


/* -------------------------------------------------------------------------- */

Cell
RaycastEngine::
horzWall(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& point,
	int ray) const noexcept
{
	int c = int(point.first / wMap.getCellDx());
	int r = int(point.second / wMap.getCellDy());

	if (ray >= camera.deg180() && ray < camera.deg360()) {
		--r;
	}

	if (c >= int(wMap.getColCount())) {
		c = wMap.getColCount() - 1;
	}
	else if (c < 0) {
		c = 0;
	}

	if (r >= int(wMap.getRowCount())) {
		r = wMap.getRowCount() - 1;
	}
	else if (r < 0) {
		r = 0;
	}

	return (wMap[r][c]);
}


/* -------------------------------------------------------------------------- */

Cell
RaycastEngine::
vertWall(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& point,
	int ray) const noexcept
{
	int c = int(point.first / wMap.getCellDx());
	int r = int(point.second / wMap.getCellDy());

	if (ray >= camera.deg90() && ray < camera.deg270()) {
		--c;
	}

	if (c >= int(wMap.getColCount())) {
		c = wMap.getColCount() - 1;
	}
	else if (c < 0) {
		c = 0;
	}

	if (r >= int(wMap.getRowCount())) {
		r = wMap.getRowCount() - 1;
	}
	else if (r < 0) {
		r = 0;
	}

	return (wMap[r][c]);
}


/* -------------------------------------------------------------------------- */

Cell
RaycastEngine::
horzIntWall(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& point,
	int ray) const noexcept
{
	int c = int(point.first / wMap.getCellDx());
	int r = int(point.second / wMap.getCellDy());

	if (!(ray >= camera.deg180() && ray < camera.deg360())) {
		--r;
	}

	if (c >= int(wMap.getColCount())) {
		c = wMap.getColCount() - 1;
	}
	else if (c < 0) {
		c = 0;
	}

	if (r >= int(wMap.getRowCount())) {
		r = wMap.getRowCount() - 1;
	}
	else if (r < 0) {
		r = 0;
	}

	return (wMap[r][c]);
}


/* -------------------------------------------------------------------------- */

Cell
RaycastEngine::
vertIntWall(
	const Player& camera,
	const WorldMap& wMap,
	const Point2d& point,
	int ray) const noexcept
{
	int c = int(point.first / wMap.getCellDx());
	int r = int(point.second / wMap.getCellDy());

	if (!(ray >= camera.deg90() && ray < camera.deg270())) {
		--c;
	}

	if (c >= int(wMap.getColCount())) {
		c = wMap.getColCount() - 1;
	}
	else if (c < 0) {
		c = 0;
	}

	if (r >= int(wMap.getRowCount())) {
		r = wMap.getRowCount() - 1;
	}
	else if (r < 0) {
		r = 0;
	}

	return (wMap[r][c]);
}


/* -------------------------------------------------------------------------- */

void
RaycastEngine::
shadingStretchBtl(
	int xDest,
	int yDest,
	int heightDest,
	int xSrc,
	int ySrc,
	int height_source,
	int widthSrc,
	int maxVisibleY,
	double depthPar,
	const Texture* texture,
	double wallDepth,
	const Texture* overlayTexture)
{
	if (!texture) {
		return;
	}

	heightDest += 2;

	double step = double(height_source) / double(heightDest);

	double ys = double(ySrc);
	int yd = yDest - 1;
	int max_yd = std::min(maxVisibleY, heightDest + yDest);

	if (yd < 0) {
		ys += (-yd) * step;
		yd = 0;
	}

	while (yd < max_yd && ys < height_source) {
		Color c = panelPixel(*texture, xSrc, int(ys), widthSrc, height_source);
		c = overlayWallPixel(
			c,
			overlayTexture,
			xSrc,
			int(ys) % height_source);
		const auto depthIndex = static_cast<size_t>(yd)
			* static_cast<size_t>(m_columnDepthBuffer.width())
			+ static_cast<size_t>(xDest);
		if (depthIndex < m_opaquePixelDepthBuffer.size()) {
			m_opaquePixelDepthBuffer[depthIndex] = std::min(
				m_opaquePixelDepthBuffer[depthIndex],
				wallDepth);
		}

		drawPixel32(
			xDest,
			yd,
			shadeWorldColor(c, std::min(1.0, depthPar) * m_brightness));

		++yd;
		ys += step;
	}
}


/* -------------------------------------------------------------------------- */

void
RaycastEngine::
transpShadingStretchBtl(
	int xDest,
	int yDest,
	int heightDest,
	int xSrc,
	int ySrc,
	int height_source,
	int widthSrc,
	int maxVisibleY,
	double depthPar,
	const Texture* texture,
	int transpC,
	double wallDepth,
	const Texture* overlayTexture)
{
	if (!texture) {
		return;
	}

	heightDest += 2;

	double step = double(height_source) / double(heightDest);

	double ys = double(ySrc);

	int yd = yDest - 1;
	int max_yd = std::min(maxVisibleY, heightDest + yDest);

	if (yd < 0) {
		ys += (-yd) * step;
		yd = 0;
	}

	while (yd < max_yd && ys < height_source) {
		Color c = panelPixel(*texture, xSrc, int(ys), widthSrc, height_source);
		bool becameOpaque = false;
		const auto baseIsTransparent = isTransparentTexturePixel(
			*texture,
			c,
			static_cast<Color>(transpC));
		c = overlayWallPixel(
			c,
			overlayTexture,
			xSrc,
			int(ys),
			baseIsTransparent,
			&becameOpaque);

		if (!baseIsTransparent || becameOpaque) {
			const auto depthIndex = static_cast<size_t>(yd)
				* static_cast<size_t>(m_columnDepthBuffer.width())
				+ static_cast<size_t>(xDest);
			if (depthIndex < m_spritePixelDepthBuffer.size()
				&& wallDepth >= m_spritePixelDepthBuffer[depthIndex]) {
				++yd;
				ys += step;
				continue;
			}

			if (depthIndex < m_opaquePixelDepthBuffer.size()
				&& wallDepth >= m_opaquePixelDepthBuffer[depthIndex]) {
				++yd;
				ys += step;
				continue;
			}

			c = shadeWorldColor(c, std::min(1.0, depthPar) * m_brightness);
			const auto sampleHasAlpha = texture->hasAlpha()
				|| (becameOpaque && colorAlpha(c) > 0 && colorAlpha(c) < 255);
			if (sampleHasAlpha && colorAlpha(c) < 255) {
				drawAlphaPixel32(xDest, yd, c);
			}
			else {
				drawPixel32(xDest, yd, c);
			}

			if (depthIndex < m_opaquePixelDepthBuffer.size()) {
				m_opaquePixelDepthBuffer[depthIndex] = std::min(
					m_opaquePixelDepthBuffer[depthIndex],
					wallDepth);
			}
		}

		++yd;
		ys += step;
	}
}


/* -------------------------------------------------------------------------- */

double RaycastEngine::rayToRadians(const Player& camera, int ray) noexcept
{
	while (ray < 0) {
		ray += camera.deg360();
	}

	while (ray >= camera.deg360()) {
		ray -= camera.deg360();
	}

	return (static_cast<double>(ray) / static_cast<double>(camera.deg360()))
		* PI
		* 2.0;
}


/* -------------------------------------------------------------------------- */

void RaycastEngine::renderSprites(
	const Player& camera,
	const WorldMap& wMap,
	std::span<const Sprite> sprites)
{
	struct VisibleSprite {
		const Sprite* sprite = nullptr;
		const SpriteFrame* frame = nullptr;
		const Texture* texture = nullptr;
		SpriteScreenProjection projection;
	};

	if (sprites.empty()) {
		return;
	}

	std::vector<VisibleSprite> visibleSprites;

	int cameraFacingRay = camera.getAlpha() + camera.degHalfVisual();
	if (cameraFacingRay >= camera.deg360()) {
		cameraFacingRay -= camera.deg360();
	}

	SpriteProjectionInput input;
	input.cameraX = camera.getX();
	input.cameraY = camera.getY();
	input.cameraFacingRadians = rayToRadians(camera, cameraFacingRay);
	input.fieldOfViewRadians = rayToRadians(camera, camera.degHalfVisual() * 2);
	input.screenWidth = static_cast<uint32_t>(camera.getXProjRes());
	input.screenHeight = static_cast<uint32_t>(camera.getYProjRes());
	input.verticalCenterOffsetRows = static_cast<double>(camera.getSlope()) * 0.5;
	input.projectionScaleRows = m_scale;
	input.worldCellHeight = static_cast<double>(wMap.getCellDy());
	input.projectionCenter = camera.getCenterProj();

	for (const auto& sprite : sprites) {
		const auto projection = SpriteProjector::project(sprite, input);
		if (!SpriteProjector::hasVisibleColumn(projection, m_columnDepthBuffer)) {
			continue;
		}

		const auto* frame = sprite.frameForCamera(camera.getX(), camera.getY());
		if (!frame) {
			continue;
		}

		const auto* texture = wMap.getTexture(frame->textureKey);
		if (!texture || texture->empty()) {
			continue;
		}

		visibleSprites.push_back({ &sprite, frame, texture, projection });
	}

	std::sort(
		visibleSprites.begin(),
		visibleSprites.end(),
		[](const VisibleSprite& lhs, const VisibleSprite& rhs) {
			return lhs.projection.depth > rhs.projection.depth;
		});

	for (const auto& visible : visibleSprites) {
		const auto& projection = visible.projection;
		const auto* texture = visible.texture;
		const auto spriteShading = std::min(
			1.0,
			(m_scale / std::max(1.0, projection.depth)) / m_depthShadingPar)
			* m_brightness;

		const int spriteWidth = projection.rightColumn - projection.leftColumn;
		const int spriteHeight = projection.bottomRow - projection.topRow;

		if (spriteWidth <= 0 || spriteHeight <= 0) {
			continue;
		}

		const int firstColumn = std::max(0, projection.leftColumn);
		const int lastColumn = std::min(
			camera.getXProjRes() - 1,
			projection.rightColumn);

		for (int column = firstColumn; column <= lastColumn; ++column) {
			if (projection.depth >= m_columnDepthBuffer.depth(column)) {
				continue;
			}

			const auto textureX = static_cast<uint32_t>(
				((column - projection.leftColumn)
					* static_cast<int>(texture->width()))
				/ spriteWidth);

			const int firstRow = std::max(0, projection.topRow);
			const int lastRow = std::min(
				camera.getYProjRes() - 1,
				projection.bottomRow);

			for (int row = firstRow; row <= lastRow; ++row) {
				const auto textureY = static_cast<uint32_t>(
					((row - projection.topRow)
						* static_cast<int>(texture->height()))
					/ spriteHeight);

				auto color = texture->getPixel(textureX, textureY);
				if (isTransparentTexturePixel(
					*texture,
					color,
					visible.sprite->transparentColor)) {
					continue;
				}
				color = shadeWorldColor(color, spriteShading);

				if (texture->hasAlpha() && colorAlpha(color) < 255) {
					drawAlphaPixel32(column, row, color);
				}
				else {
					drawPixel32(column, row, color);
				}
				const auto depthIndex = static_cast<size_t>(row)
					* static_cast<size_t>(camera.getXProjRes())
					+ static_cast<size_t>(column);
				if (depthIndex < m_spritePixelDepthBuffer.size()) {
					m_spritePixelDepthBuffer[depthIndex] = std::min(
						m_spritePixelDepthBuffer[depthIndex],
						projection.depth);
				}
			}
		}
	}
}


/* -------------------------------------------------------------------------- */

void RaycastEngine::renderViewWeapon(const Player& camera, const ViewWeapon& weapon)
{
	if (m_frameBuffer.empty()) {
		return;
	}

	const auto screenWidth = std::min(static_cast<int>(m_frameBuffer.width()), camera.getXProjRes());
	const auto screenHeight = std::min(static_cast<int>(m_frameBuffer.height()), camera.getYProjRes());
	const auto placement = weapon.framePlacement(screenWidth, screenHeight);
	if (!placement) {
		return;
	}
	const auto& [texture, originX, originY, destWidth, destHeight] = *placement;

	const auto firstX = std::max(0, originX);
	const auto lastX = std::min(screenWidth - 1, originX + destWidth - 1);
	const auto firstY = std::max(0, originY);
	const auto lastY = std::min(screenHeight - 1, originY + destHeight - 1);

	for (int y = firstY; y <= lastY; ++y) {
		const auto textureY = static_cast<uint32_t>(
			((y - originY) * static_cast<int>(texture->height())) / destHeight);

		for (int x = firstX; x <= lastX; ++x) {
			const auto textureX = static_cast<uint32_t>(
				((x - originX) * static_cast<int>(texture->width())) / destWidth);
			const auto color = texture->getPixel(textureX, textureY);
			if (texture->hasAlpha()) {
				drawAlphaPixel32(x, y, color);
			}
			else if (color != TRANSP_COLOR) {
				drawPixel32(x, y, color);
			}
		}
	}
}


/* -------------------------------------------------------------------------- */

void
RaycastEngine::
renderTranspWall(
	const Player& camera,
	const WorldMap& wMap,
	bool render_internal_wall)
{
	struct TransparentWallHit {
		Cell mapKey = 0;
		Point2d point{};
		double distance = 0.0;
		bool vertical = true;
		std::pair<int, int> cell{ 0, 0 };
	};

	int cameraRayOffset = camera.getAlpha();
	const auto cameraCell = std::pair<int, int>{
		camera.getRow(wMap.getCellDy()),
		camera.getCol(wMap.getCellDx())
	};

	// main casting loop (for each pixel of projection x coord...). Kept serial:
	// the transparent pass is cheap (few hits) and parallel-dispatch overhead
	// would outweigh the work; the heavy lifting is the opaque pass above.
	for (int ray = 0; ray < camera.getXProjRes(); ++ray) {
		int relRay = ray + cameraRayOffset;

		if (relRay < 0) relRay += camera.deg360();
		else if (relRay >= camera.deg360()) relRay -= camera.deg360();

		double M = camera.tan(relRay);
		double M1 = camera.invtan(relRay);

		//Search first intersection with the grid (WorldMap)
		Point2d pv;
		Point2d ph;

		horzint1st(camera, wMap, relRay, M1, ph);
		vertint1st(camera, wMap, relRay, M, pv);

		Cell hCellVal = 0;
		Cell vCellVal = 0;

		Cell mapKey = 0;

		bool v_not_found = false;
		bool h_not_found = false;
		// At most 8 transparent hits per column; a fixed stack buffer avoids a
		// heap allocation on every column of every frame (two passes).
		std::array<TransparentWallHit, 8> hits;
		size_t hitCount = 0;

		while ((!v_not_found || !h_not_found) && hitCount < hits.size()) {
			if (render_internal_wall) {
				while (!v_not_found
					&& (vCellVal = vertIntWall(camera, wMap, pv, relRay), !MapCell::hasAnyWall(vCellVal))) {
					vertint(camera, wMap, pv, relRay, M, pv);
					if (!isInClientRect(wMap, pv)) {
						v_not_found = true;
						break;
					}
				}

				while (!h_not_found
					&& (hCellVal = horzIntWall(camera, wMap, ph, relRay), !MapCell::hasAnyWall(hCellVal))) {
					horzint(camera, wMap, ph, relRay, M1, ph);
					if (!isInClientRect(wMap, ph)) {
						h_not_found = true;
						break;
					}
				}
			}
			else {
				while (!v_not_found
					&& (vCellVal = vertWall(camera, wMap, pv, relRay), !MapCell::hasAnyWall(vCellVal))) {
					vertint(camera, wMap, pv, relRay, M, pv);
					if (!isInClientRect(wMap, pv)) {
						v_not_found = true;
						break;
					}
				}

				while (!h_not_found
					&& (hCellVal = horzWall(camera, wMap, ph, relRay), !MapCell::hasAnyWall(hCellVal))) {
					horzint(camera, wMap, ph, relRay, M1, ph);
					if (!isInClientRect(wMap, ph)) {
						h_not_found = true;
						break;
					}
				}
			}

			if (v_not_found && h_not_found) {
				break;
			}

			//Compute the distance with intersections
			const double dh = h_not_found ? POSITIVE_INFINITY : horzDist(camera, ph, relRay);
			const double dv = v_not_found ? POSITIVE_INFINITY : vertDist(camera, pv, relRay);

			bool vert = true;

			//What's the nearest to the player ?
			if (dh < dv) {
				mapKey = hCellVal;
				vert = false;
			}
			else {
				mapKey = vCellVal;
			}

			if (render_internal_wall && MapCell::hasSolidWall(mapKey)) {
				break;
			}

			const auto hitPoint = vert ? pv : ph;
			if (rayExitsMapAtTransparentHit(
				wMap,
				camera,
				relRay,
				vert,
				hitPoint)) {
				break;
			}

			const auto wallKey = MapCell::transparentWallTexture(mapKey);

			if (!wallKey) {
				break;
			}

			const auto hitCell = [&]() {
				int c = int(hitPoint.first / wMap.getCellDx());
				int r = int(hitPoint.second / wMap.getCellDy());

				if (render_internal_wall) {
					if (vert) {
						if (!(relRay >= camera.deg90() && relRay < camera.deg270())) {
							--c;
						}
					}
					else if (!(relRay >= camera.deg180() && relRay < camera.deg360())) {
						--r;
					}
				}
				else {
					if (vert) {
						if (relRay >= camera.deg90() && relRay < camera.deg270()) {
							--c;
						}
					}
					else if (relRay >= camera.deg180() && relRay < camera.deg360()) {
						--r;
					}
				}

				if (c >= int(wMap.getColCount())) {
					c = wMap.getColCount() - 1;
				}
				else if (c < 0) {
					c = 0;
				}

				if (r >= int(wMap.getRowCount())) {
					r = wMap.getRowCount() - 1;
				}
				else if (r < 0) {
					r = 0;
				}

				return std::pair<int, int>{ r, c };
				}();

			hits[hitCount++] = { mapKey, hitPoint, vert ? dv : dh, vert, hitCell };

			if (vert) {
				vertint(camera, wMap, pv, relRay, M, pv);
				v_not_found = !isInClientRect(wMap, pv);
			}
			else {
				horzint(camera, wMap, ph, relRay, M1, ph);
				h_not_found = !isInClientRect(wMap, ph);
			}
		}

		for (size_t hi = hitCount; hi-- > 0; ) {
			const TransparentWallHit* hitIt = &hits[hi];
			const auto mapKey = hitIt->mapKey;
			const auto& hitPoint = hitIt->point;
			const auto d = hitIt->distance;
			const auto vert = hitIt->vertical;
			const bool hitOnPlayerCell = (hitIt->cell == cameraCell);
			const bool effectiveInternalWall = render_internal_wall || hitOnPlayerCell;
			const auto face = wallFaceForHit(
				camera,
				relRay,
				vert,
				effectiveInternalWall);
			const auto wallLayer = wMap.transparentWallTextureLayerAt(
				hitIt->cell.first,
				hitIt->cell.second,
				MapCell::transparentWallTexture(mapKey),
				face,
				effectiveInternalWall);
			const auto wallKey = wallLayer.base;
			const auto wallHeight = MapCell::upperWallTexture(mapKey);
			const bool hitCameraCell = hitIt->cell == cameraCell;

			//Compute the view distort LTU
			int distortDeg = ray - camera.degHalfVisual();

			if (distortDeg >= camera.deg360()) {
				distortDeg -= camera.deg360();
			}
			else if (distortDeg < 0) {
				distortDeg += camera.deg360();
			}

			double viewDistortLut = camera.cos(distortDeg);
			double scaledDistortLut = m_scale / viewDistortLut;
			const double correctedDepth = d * viewDistortLut;

			int k = 0;
			int centerProj = 0;
			int ceilingProj = 0;

			//Prevent division by zero
			if (d > double(0.0)) {
				k = int(scaledDistortLut / d);
				centerProj = int(k * camera.getCenterProj());
				ceilingProj = k - centerProj;
			}

			if (unsigned(k) < POSITIVE_INFINITY) {
				////////////////////
				// Walls rendering 

				int cellBound = 0;
				int currentCellRay = 0;

				if (vert) {
					cellBound = wMap.getCellDy();
					currentCellRay = int(hitPoint.second) % cellBound;
				}
				else {
					cellBound = wMap.getCellDx();
					currentCellRay = int(hitPoint.first) % cellBound;
				}

				if (shouldMirrorWallColumn(camera, relRay, vert)) {
					currentCellRay = (cellBound - 1) - currentCellRay;
				}

				if (currentCellRay >= 0 && currentCellRay < cellBound) {
					int x_coord_source = currentCellRay;

					double shadingAttr = double(k) / double(m_depthShadingPar);

					if (wallHeight && !hitCameraCell) {
						transpShadingStretchBtl(
							ray,
							((camera.getSlope() + camera.getYProjRes()) >> 1) - ceilingProj - k,
							k,
							x_coord_source,
							0,
							wMap.getCellDy(), //height
							wMap.getCellDx(), //width (do not invert it)
							camera.getYProjRes(),
							shadingAttr,
							wMap.getTexture(wallHeight),
							TRANSP_COLOR,
							correctedDepth
						);
					}

					if (MapCell::isTransparentTexture(wallKey)) {
						continue; // The glass is broken.
					}
					transpShadingStretchBtl(
						ray,
						((camera.getSlope() + camera.getYProjRes()) >> 1) - ceilingProj,
						k,
						x_coord_source,
						0,
						wMap.getCellDy(), //height
						wMap.getCellDx(), //width (do not invert it)
						camera.getYProjRes(),
						shadingAttr,
						wMap.getTexture(wallKey),
						TRANSP_COLOR,
						correctedDepth,
						wallLayer.overlay ? wMap.getTexture(wallLayer.overlay) : nullptr
					);
				} // if current_cell...
			} // if k...
		}

	} // for ray

}


/* -------------------------------------------------------------------------- */

// A telescopic sight shows the middle of the picture, larger.
static void enlargeMiddle(FrameBuffer& frame, double zoom)
{
	const auto width = frame.width(), height = frame.height();
	const std::vector<FrameBuffer::Pixel> source(frame.pixels(), frame.pixels() + static_cast<size_t>(width) * height);
	const auto from = [zoom](uint32_t at, uint32_t size) {
		return static_cast<size_t>((at + 0.5 - size * 0.5) / zoom + size * 0.5);
	};
	for (uint32_t y = 0; y < height; ++y) {
		const auto row = from(y, height) * width;
		for (uint32_t x = 0; x < width; ++x) {
			frame.pixels()[static_cast<size_t>(y) * width + x] = source[row + from(x, width)];
		}
	}
}

void
RaycastEngine::
renderToFrameBuffer(
	const RenderSceneView& scene,
	uint32_t width,
	uint32_t height)
{
	const auto profileStart = std::chrono::steady_clock::now();
	const auto& camera = scene.camera;
	const auto& wMap = scene.map;

	if (m_frameBuffer.width() != width ||
		m_frameBuffer.height() != height) {
		m_frameBuffer.resize(width, height);
	}

	if (m_columnDepthBuffer.width() != static_cast<uint32_t>(camera.getXProjRes())) {
		m_columnDepthBuffer.resize(camera.getXProjRes());
	}
	else {
		m_columnDepthBuffer.clear();
	}

	const auto spriteDepthSize = static_cast<size_t>(camera.getXProjRes())
		* static_cast<size_t>(camera.getYProjRes());
	m_spritePixelDepthBuffer.assign(spriteDepthSize, ColumnDepthBuffer::farDepth());
	m_opaquePixelDepthBuffer.assign(spriteDepthSize, ColumnDepthBuffer::farDepth());

	const auto skyTexture = wMap.getTexture(MapCell::TRANSPARENT_TEXTURE_KEY);

	const int cameraRayOffset = camera.getAlpha();
	const int cameraXPos = camera.getX();
	const int cameraYPos = camera.getY();

	const int org_x_res = camera.getXProjRes();

	const auto profileSky0 = std::chrono::steady_clock::now();

	if (skyTexture) {
		skyTexture->fillBuffer(
			m_frameBuffer.data(),
			m_frameBuffer.width(),
			m_frameBuffer.height(),
			cameraRayOffset /*+ m_fps/30*/,
			org_x_res);
	}

	const auto profileSky1 = std::chrono::steady_clock::now();

	// One caster for the whole frame; it only holds a reference to the player.
	const RayCaster caster(camera);

	// main casting loop (for each pixel of projection x coord...). Columns are
	// independent, so the range is split across hardware threads; each column
	// writes only its own framebuffer column and per-column depth indices.
	auto renderColumnRange = [&](int rayBegin, int rayEnd) {
	for (int ray = rayBegin; ray < rayEnd; ++ray) {
		int relRay = ray + cameraRayOffset;

		if (relRay < 0) relRay += camera.deg360();
		else if (relRay >= camera.deg360()) relRay -= camera.deg360();

		const auto hit = caster.castSolidWallRay(wMap, relRay);

		if (!hit.found) {
			continue;
		}

		const auto wallKey = MapCell::solidWallTexture(hit.cell);
		const auto wallHeight = MapCell::upperWallTexture(hit.cell);

		//Compute the view distort LTU
		int distortDeg = ray - camera.degHalfVisual();

		if (distortDeg >= camera.deg360()) {
			distortDeg -= camera.deg360();
		}
		else if (distortDeg < 0) {
			distortDeg += camera.deg360();
		}

		const double viewDistortLut = camera.cos(distortDeg);
		const double scaledDistortLut = m_scale / viewDistortLut;
		const double playerHeightRatio = camera.getCenterProj();
		const double floorScaledDistortLut = scaledDistortLut * playerHeightRatio;
		const double ceilScaledDistortLut =
			scaledDistortLut * (1.0 - playerHeightRatio);
		const double minWallDistance =
			std::max(1.0, std::min(wMap.getCellDx(), wMap.getCellDy()) / 16.0);
		const double renderDistance = std::max(hit.distance, minWallDistance);

		if (hit.distance > 0.0 && wallKey && !MapCell::isTransparentTexture(wallKey)) {
			m_columnDepthBuffer.setNearestDepth(
				ray, renderDistance * viewDistortLut);
		}
		const double correctedDepth = renderDistance * viewDistortLut;

		int k = 0;
		int centerProj = 0;
		int ceilingProj = 0;

		//Prevent division by zero
		if (renderDistance > 0.0) {
			k = int(scaledDistortLut / renderDistance);
			centerProj = int(k * camera.getCenterProj());
			ceilingProj = k - centerProj;
		}

		if (unsigned(k) < POSITIVE_INFINITY) {
			// Ceil rendering 
			int ceilBottom = ((camera.getYProjRes() + camera.getSlope()) >> 1);

			//For each visible y-coord of screen
			for (int ceilRay = 0; ceilRay < (ceilBottom - ceilingProj); ++ceilRay) {
				const double deltaC = ceilBottom - ceilRay;

				if (deltaC <= 0.0) continue;

				const double distToPtOnCeiling = ceilScaledDistortLut / deltaC;

				const int xPicture = int(camera.cos(relRay) * distToPtOnCeiling) + cameraXPos;
				const int yPicture = int(camera.sin(relRay) * distToPtOnCeiling) + cameraYPos;

				const int cellDx = wMap.getCellDx();
				const int cellDy = wMap.getCellDy();

				MapCell::TextureKey ceilKey = 0;

				const int row = yPicture / cellDy;
				const int col = xPicture / cellDx;

				if (row<int(wMap.getRowCount()) && col<int(wMap.getColCount()) && col >= 0 && row >= 0) {
					const Cell mapKey = wMap[row][col];

					if (wMap.isSolidCellHit(row, col, mapKey))
						continue;

					ceilKey = MapCell::ceilingTexture(mapKey);
				}
				else {
					continue;
				}

				if (MapCell::isTransparentTexture(ceilKey)) {
					continue;
				}

				const auto texture = wMap.getTexture(ceilKey);
				if (!texture) {
					continue;
				}

				const double shadingAttr = m_ceilFloorShadingPar / double(distToPtOnCeiling);

				const Color c = panelPixel(*texture, xPicture, yPicture, cellDx, cellDy);
				const auto depthIndex = static_cast<size_t>(ceilRay)
					* static_cast<size_t>(camera.getXProjRes())
					+ static_cast<size_t>(ray);
				if (depthIndex < m_opaquePixelDepthBuffer.size()) {
					m_opaquePixelDepthBuffer[depthIndex] = std::min(
						m_opaquePixelDepthBuffer[depthIndex],
						distToPtOnCeiling * viewDistortLut);
				}

				drawPixel32(
					ray,
					ceilRay,
					shadeWorldColor(c, std::min(1.0, shadingAttr) * m_brightness));
			}

			// Floor rendering
			for (int floorRay = camera.getSlope();
				floorRay < (ceilBottom + centerProj);
				++floorRay)
			{
				const double deltaC = ceilBottom - floorRay;
				if (deltaC <= 0.0) continue;

				const double distToPtOnCeiling = floorScaledDistortLut / deltaC;

				const int xPicture = int(camera.cos(relRay) * distToPtOnCeiling) + cameraXPos;
				const int yPicture = int(camera.sin(relRay) * distToPtOnCeiling) + cameraYPos;

				const int cellDx = wMap.getCellDx();
				const int cellDy = wMap.getCellDy();

				MapCell::TextureKey floorKey = 0;

				const int row = yPicture / cellDy;
				const int col = xPicture / cellDx;

				if ((row<int(wMap.getRowCount())) && col<int(wMap.getColCount()) && row >= 0 && col >= 0) {
					const Cell mapKey = wMap[row][col];
					if (wMap.isSolidCellHit(row, col, mapKey)) continue;
					floorKey = MapCell::floorTexture(mapKey);
				}
				else {
					continue;
				}

				if (MapCell::isTransparentTexture(floorKey)) {
					continue;
				}

				const auto texture = wMap.getTexture(floorKey);
				if (!texture) {
					continue;
				}

				const double shadingAttr = m_ceilFloorShadingPar / double(distToPtOnCeiling);
				const Color c = panelPixel(*texture, xPicture, yPicture, cellDx, cellDy);

				const int y = camera.getSlope() + camera.getYProjRes() - floorRay;
				const auto depthIndex = static_cast<size_t>(y)
					* static_cast<size_t>(camera.getXProjRes())
					+ static_cast<size_t>(ray);
				if (depthIndex < m_opaquePixelDepthBuffer.size()) {
					m_opaquePixelDepthBuffer[depthIndex] = std::min(
						m_opaquePixelDepthBuffer[depthIndex],
						distToPtOnCeiling * viewDistortLut);
				}

				drawPixel32(
					ray,
					y,
					shadeWorldColor(c, std::min(1.0, shadingAttr) * m_brightness));
			} // for


			////////////////////
			// Walls rendering
			if (wallKey && !MapCell::isTransparentTexture(wallKey)) {
				int cellBound = 0;
				int currentCellRay = 0;

				// Determine the cell bound
				if (hit.vertical) {
					cellBound = wMap.getCellDy();
					currentCellRay = int(hit.point.second) % cellBound;
				}
				else {
					cellBound = wMap.getCellDx();
					currentCellRay = int(hit.point.first) % cellBound;
				}

				if (shouldMirrorWallColumn(camera, relRay, hit.vertical)) {
					currentCellRay = (cellBound - 1) - currentCellRay;
				}

				const double shadingAttr = double(k) / double(m_depthShadingPar);
				const int horizonY = ((camera.getSlope() + camera.getYProjRes()) >> 1);
				const int cellDy = wMap.getCellDy();

				bool renderedAnyExtraSpan = false;
				if (hit.block != nullptr) {
					for (const auto& span : hit.block->walls) {
						if (span.kind != nu::rcade::WallSpanKind::Solid) {
							continue;
						}

						const auto spanTextureLayer = wMap.textureLayerForWallSpanAt(
							hit.row,
							hit.column,
							span,
							hit.face);
						const auto spanTextureKey = spanTextureLayer.base;
						if (!spanTextureKey || MapCell::isTransparentTexture(spanTextureKey)) {
							continue;
						}

						const int spanTopWorld = span.top;
						const int spanBottomWorld = span.bottom;
						const int spanTopScreen = horizonY + centerProj - int((double(k) * spanTopWorld) / cellDy);
						const int spanBottomScreen = horizonY + centerProj - int((double(k) * spanBottomWorld) / cellDy);
						int spanHeight = spanBottomScreen - spanTopScreen;
						if (spanHeight <= 0) {
							continue;
						}

						shadingStretchBtl(
							ray,
							spanTopScreen,
							spanHeight,
							currentCellRay,
							0,
							cellDy,
							wMap.getCellDx(),
							camera.getYProjRes(),
							shadingAttr,
							wMap.getTexture(spanTextureKey),
							correctedDepth,
							spanTextureLayer.overlay ? wMap.getTexture(spanTextureLayer.overlay) : nullptr);

						if (spanBottomWorld >= cellDy) {
							// span starts above the floor: ceiling slice visible beneath top of span
							const int ceilBottom = horizonY;
							for (int ceilRay = 0;
								ceilRay < (ceilBottom - ceilingProj);
								++ceilRay)
							{
								const double deltaC = ceilBottom - ceilRay;
								if (deltaC <= 0.0) continue;
								const double distToPtOnCeiling = ceilScaledDistortLut / deltaC;
								const int xPicture = int(camera.cos(relRay) * distToPtOnCeiling) + cameraXPos;
								const int yPicture = int(camera.sin(relRay) * distToPtOnCeiling) + cameraYPos;
								const int cellDx = wMap.getCellDx();
								const int row = yPicture / cellDy;
								const int col = xPicture / cellDx;
								if (row < 0 || col < 0
									|| row >= int(wMap.getRowCount())
									|| col >= int(wMap.getColCount())) {
									continue;
								}

								const Cell mapKey = wMap[row][col];
								if (wMap.isSolidCellHit(row, col, mapKey)) {
									continue;
								}

								const auto ceilKey = MapCell::ceilingTexture(mapKey);
								if (MapCell::isTransparentTexture(ceilKey)) {
									continue;
								}

								const auto texture = wMap.getTexture(ceilKey);
								if (!texture) {
									continue;
								}

								const double shadingC = m_ceilFloorShadingPar / double(distToPtOnCeiling);
								const Color c = panelPixel(*texture, xPicture, yPicture, cellDx, cellDy);
								const auto depthIndex = static_cast<size_t>(ceilRay)
									* static_cast<size_t>(camera.getXProjRes())
									+ static_cast<size_t>(ray);
								if (depthIndex < m_opaquePixelDepthBuffer.size()) {
									m_opaquePixelDepthBuffer[depthIndex] = std::min(
										m_opaquePixelDepthBuffer[depthIndex],
										distToPtOnCeiling * viewDistortLut);
								}

								drawPixel32(
									ray,
									ceilRay,
									shadeWorldColor(c, std::min(1.0, shadingC) * m_brightness));
							}
						}

						renderedAnyExtraSpan = true;
					}
				}

				if (!renderedAnyExtraSpan) {
					const auto currentTexture = wMap.getTexture(wallKey);
					if (wallHeight) {
						shadingStretchBtl(
							ray,
							horizonY - ceilingProj - k,
							k,
							currentCellRay,
							0,
							cellDy,
							wMap.getCellDx(),
							camera.getYProjRes(),
							shadingAttr,
							wMap.getTexture(wallHeight),
							correctedDepth);

						// Ceil rendering above the upper wall
						const int ceilBottom = horizonY;
						for (int ceilRay = 0;
							ceilRay < (ceilBottom - ceilingProj);
							++ceilRay)
						{
							const double deltaC = ceilBottom - ceilRay;
							if (deltaC <= 0.0) continue;
							const double distToPtOnCeiling = ceilScaledDistortLut / deltaC;
							const int xPicture = int(camera.cos(relRay) * distToPtOnCeiling) + cameraXPos;
							const int yPicture = int(camera.sin(relRay) * distToPtOnCeiling) + cameraYPos;
							const int cellDx = wMap.getCellDx();
							const int row = yPicture / cellDy;
							const int col = xPicture / cellDx;
							if (row < 0 || col < 0
								|| row >= int(wMap.getRowCount())
								|| col >= int(wMap.getColCount())) {
								continue;
							}

							const Cell mapKey = wMap[row][col];
							if (wMap.isSolidCellHit(row, col, mapKey)) continue;
							const auto ceilKey = MapCell::ceilingTexture(mapKey);
							if (MapCell::isTransparentTexture(ceilKey)) continue;
							const auto texture = wMap.getTexture(ceilKey);
							if (!texture) continue;

							const double shadingC = m_ceilFloorShadingPar / double(distToPtOnCeiling);
							const Color c = panelPixel(*texture, xPicture, yPicture, cellDx, cellDy);
							const auto depthIndex = static_cast<size_t>(ceilRay)
								* static_cast<size_t>(camera.getXProjRes())
								+ static_cast<size_t>(ray);
							if (depthIndex < m_opaquePixelDepthBuffer.size()) {
								m_opaquePixelDepthBuffer[depthIndex] = std::min(
									m_opaquePixelDepthBuffer[depthIndex],
									distToPtOnCeiling * viewDistortLut);
							}

							drawPixel32(
								ray,
								ceilRay,
								shadeWorldColor(c, std::min(1.0, shadingC) * m_brightness));
						}
					}

					shadingStretchBtl(
						ray,
						horizonY - ceilingProj,
						k,
						currentCellRay,
						0,
						cellDy,
						wMap.getCellDx(),
						camera.getYProjRes(),
						shadingAttr,
						currentTexture,
						correctedDepth);
				}
			}
		} // if k...
	} // for
	};

	parallelColumns(org_x_res, renderColumnRange);

	const auto profileWalls1 = std::chrono::steady_clock::now();

	renderSprites(camera, wMap, scene.sprites);

	const auto profileSprites1 = std::chrono::steady_clock::now();

	renderTranspWall(camera, wMap, true);  //internal
	renderTranspWall(camera, wMap, false); //external

	const auto profileTransp1 = std::chrono::steady_clock::now();

	if (scene.viewWeapon && scene.viewWeapon->zoom() > 1.0) {
		enlargeMiddle(m_frameBuffer, scene.viewWeapon->zoom());
	}
	if (scene.viewWeapon) {
		renderViewWeapon(camera, *scene.viewWeapon);
	}

	const auto profileWeapon1 = std::chrono::steady_clock::now();

	using ProfileMs = std::chrono::duration<double, std::milli>;
	m_lastProfile.skyMs = ProfileMs(profileSky1 - profileSky0).count();
	m_lastProfile.wallsFloorCeilingMs =
		ProfileMs(profileWalls1 - profileSky1).count();
	m_lastProfile.spritesMs = ProfileMs(profileSprites1 - profileWalls1).count();
	m_lastProfile.transparentWallsMs =
		ProfileMs(profileTransp1 - profileSprites1).count();
	m_lastProfile.viewWeaponMs = ProfileMs(profileWeapon1 - profileTransp1).count();
	m_lastProfile.totalMs = ProfileMs(profileWeapon1 - profileStart).count();

	++m_fps;
}




/* -------------------------------------------------------------------------- */
