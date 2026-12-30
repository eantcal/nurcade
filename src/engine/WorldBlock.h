// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "MapCell.h"

#include <array>
#include <cstdint>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nu::rcade {

	using BlockId = uint8_t;

	enum class WallSpanKind : uint8_t {
		Solid = 0,
		Transparent = 1
	};

	enum class WallFace : uint8_t {
		North = 0,
		East = 1,
		South = 2,
		West = 3
	};

	struct WallTextureAnimation {
		// -1 means all faces; otherwise use the WallFace ordinal.
		int face = -1;
		double frameDurationSeconds = 0.12;
		bool loop = true;
		std::vector<MapCell::TextureKey> textureKeys;
	};

	// Horizontal bounds in cell coordinates. WallSpan supplies the heights separately.
	struct WallFootprint {
		float minX, minZ, maxX, maxZ;
		bool operator==(const WallFootprint&) const = default;
	};

	struct WallSpan {
		WallSpan() = default;

		WallSpan(
			MapCell::TextureKey texture,
			int32_t spanBottom,
			int32_t spanTop,
			WallSpanKind spanKind,
			bool collides) noexcept
			: textureKey(texture)
			, bottom(spanBottom)
			, top(spanTop)
			, kind(spanKind)
			, collision(collides)
		{}

		MapCell::TextureKey textureKey = 0;
		std::array<MapCell::TextureKey, 4> faceTextureKeys{};
		MapCell::TextureKey interiorTextureKey = 0;
		std::optional<WallFootprint> footprint;
		std::array<bool, 4> facesEnabled{ true, true, true, true };
		std::vector<WallTextureAnimation> baseAnimations;
		std::vector<WallTextureAnimation> overlayAnimations;
		int32_t bottom = 0;
		int32_t top = 0;
		WallSpanKind kind = WallSpanKind::Solid;
		bool collision = true;
		bool glass = false; // Shots crack it. A pane above a sill falls to pieces.

		bool isFaceEnabled(WallFace face) const noexcept
		{
			const auto index = static_cast<std::size_t>(face);
			return index < facesEnabled.size() ? facesEnabled[index] : true;
		}

		MapCell::TextureKey textureForFace(WallFace face) const noexcept
		{
			const auto index = static_cast<std::size_t>(face);
			if (index < facesEnabled.size() && !facesEnabled[index]) {
				return 0;
			}

			const auto faceTexture = index < faceTextureKeys.size()
				? faceTextureKeys[index]
				: 0;
			return faceTexture != 0 ? faceTexture : textureKey;
		}
	};

	struct DoorDefinition {
		bool enabled = false;
		bool blocksWhenClosed = true;
		std::string requiredKey;
		double triggerDistanceCells = 1.25;
		double openTimeSeconds = 0.45;
		double closeDelaySeconds = 1.0;
		std::string openSound;
		int openSoundVolumePercent = 80;
		std::vector<MapCell::TextureKey> animationTextureKeys;
		std::map<std::string, MapCell::TextureKey> lockedOverlayTextureKeysByKey;
	};

	enum class FootstepMaterial { Silent, Stone, Tile, Metal, Wood };

	// Water that moves. The current is in cells per second.
	struct Liquid {
		float flowEast = 0.0f;
		float flowSouth = 0.0f;
		double damagePerSecond = 0.0; // To a player who wades through it.
	};

	struct BlockSurface {
		MapCell::TextureKey textureKey = 0;
		int32_t height = 0;
		bool present = false;
		FootstepMaterial footstepMaterial = FootstepMaterial::Silent;
		std::optional<Liquid> liquid; // Only on floors.
		MapCell::TextureKey sideTextureKey = 0; // Where a floor is higher than the next one. 0 repeats the floor.
	};

	struct WallSegment {
		std::array<float, 2> from;
		std::array<float, 2> to;
		int32_t bottom;
		int32_t top;
		MapCell::TextureKey textureKey;
		bool collision = false;
		// The part of the image from one end to the other and from the top to the bottom.
		std::array<float, 2> u{ 0.0f, 1.0f };
		std::array<float, 2> v{ 0.0f, 1.0f };
	};

	struct FloorRamp {
		WallFace uphill = WallFace::East;
		int32_t rise = 0;
		int32_t steps = 0; // Drawn as a staircase. Who walks on it follows the slope.
	};

	struct BlockDefinition {
		std::string name;
		BlockSurface floor;
		std::optional<FloorRamp> ramp;
		BlockSurface ceiling;
		std::vector<WallSpan> walls;
		std::vector<WallSegment> wallSegments;
		DoorDefinition door;
		std::string horizonImage;
		bool hasAnySolidSpan = false;
		bool hasAnyTransparentSpan = false;
		bool hasAnyCollidingSpan = false;
		bool hasBoundedWalls = false;
	};

} // namespace nu::rcade
