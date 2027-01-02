// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#pragma once

#include "MapCell.h"
#include "Player.h"
#include "SpriteModel.h"
#include "Instruments.h"
#include "Texture.h"
#include "WorldBlock.h"

#pragma warning (disable: 4786)
#include <math.h>
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <string>

/* -------------------------------------------------------------------------- */

struct WorldColumn {
	double x;
	double y;
	int32_t radius;
	int32_t height;
	MapCell::TextureKey textureKey;
	bool collision = false;
};

struct WorldModelVertex {
	std::array<float, 3> position;
	std::array<float, 3> normal;
	std::array<float, 2> uv;
};

struct SurfaceMaterial {
	MapCell::TextureKey normalTexture;
	MapCell::TextureKey armTexture;
	int repeat = 1; // Images per cell. Keeps bricks and panels at their natural size.
};

struct WallMaterial {
	float roughness;
	float relief;
	int panels;
};

struct WorldModelMaterial {
	float metallic = 0;
	float roughness = 1;
	MapCell::TextureKey metallicRoughnessTexture = 0;
	MapCell::TextureKey normalTexture = 0;
	MapCell::TextureKey emissiveTexture = 0; // Color added regardless of the lighting.
	float panoramaReflection = 0;
	std::shared_ptr<const InstrumentPanel> instruments; // Moves parts of the emissive image, also for other models that use it.
};

struct WorldModelWalkway {
	struct Floor {
		float startZ, endZ;
		float startHalfWidth, endHalfWidth;
		float startHeight, endHeight;
	};

	struct Wall {
		float fromX, fromZ, toX, toZ;
	};

	std::vector<Floor> floors;
	std::vector<Wall> walls;
};

// Fire that moves. It is as wide as given in the middle, and its tip wavers. The sizes are fractions of the scale.
struct WorldModelFlame {
	std::array<float, 3> base;
	std::array<float, 3> tip;
	float width;
	bool steady = false; // The flame of a candle: no sparks, no smoke.
};

// Water that pours from an edge and lands further ahead. The sizes are fractions of the scale.
struct WorldModelFall {
	std::array<float, 3> from;
	std::array<float, 3> to;
	float width;
};

// A part of a level that the light of the whole level hardly reaches. In world units.
struct DarkArea {
	float minX, minZ, maxX, maxZ;
	float light; // Share of the brightness that remains.
};

// Air that hides what is far away. The distances are in world units. Only in the OpenGL renderer.
struct WorldHaze {
	std::array<float, 3> color{ 0.7f, 0.75f, 0.8f }; // In daylight.
	float start = 0.0f;
	float full = 0.0f; // Where hardly anything can be seen. Zero without haze.
	float strength = 1.0f; // The share of the picture that it covers there.
};

// Smoke or steam that rises from a place. In world units and seconds. Only in the OpenGL renderer.
struct WorldVapor {
	std::array<float, 3> at{};
	std::array<float, 3> toward{ 0.0f, 1.0f, 0.0f };
	std::array<float, 2> drift{}; // Where the wind carries it, until it vanishes.
	std::array<float, 3> color{ 0.9f, 0.92f, 0.94f };
	float rise = 0.0f;
	float width = 0.0f; // At the source.
	float spread = 0.0f; // At the end.
	float density = 0.3f;
	float seconds = 4.0f; // How long a puff lasts.
	float every = 0.0f; // Seconds between two jets. Zero when it never stops.
};

// A lamp that lights in one direction. Its beam shows in the air. In world units, seconds and radians. Only in the OpenGL renderer.
struct WorldBeam {
	std::array<float, 3> at{};
	std::array<float, 3> color{ 1.0f, 0.95f, 0.85f };
	float yaw = 0.0f; // Zero is east and a quarter turn is south.
	float pitch = 0.0f; // Negative looks down.
	float angle = 0.5f; // The whole cone.
	float reach = 0.0f;
	float radius = 0.0f; // Of the lamp.
	float light = 1.0f; // On what it meets.
	float glow = 1.0f; // In the air.
	float sweep = 0.0f; // It swings by this angle, or keeps turning when it is a whole turn.
	float sweepSeconds = 0.0f;
	bool faulty = false; // A bad contact.
};

// Moving clouds on worlds with a solar sky mask. They go from few to many and back. Only in the OpenGL renderer.
struct WorldClouds {
	float least = 0.0f; // Shares of the sky.
	float most = 0.0f; // Zero without them.
	float seconds = 300.0f; // From few clouds to few clouds again.
};

struct WorldModelMesh {
	MapCell::TextureKey textureKey = 0;
	std::vector<WorldModelVertex> vertices;
	std::vector<std::uint32_t> indices;
	std::optional<WorldModelMaterial> material;
	std::string assetName;
	std::optional<WorldModelWalkway> walkway;
	std::vector<WorldModelFlame> flames; // Only in the OpenGL renderer. The light of the model flickers with them.
	std::vector<WorldModelFall> falls; // Only in the OpenGL renderer.
	nu::rcade::FootstepMaterial footstepMaterial = nu::rcade::FootstepMaterial::Stone;
};

struct WorldModelLight {
	std::array<float, 3> color;
	double range;
	double intensity;
	double heightFraction;
};

struct WorldModel {
	std::shared_ptr<const WorldModelMesh> mesh;
	double x;
	double y;
	double yawDegrees;
	double height;
	bool collision = false;
	std::optional<WorldModelLight> light;
	double elevation = 0.0;
	bool backdrop = false; // Distant scenery: no shadows, and its lights come on at dusk.
	// The leaf of a hinged door turns around its origin, by this angle, with the door of its cell.
	// The angle is for a push from the south or the east. From the other side the leaf turns the other way.
	double swingDegrees = 0.0;
	bool swingsOneWay = false; // Always turns by the angle, whoever pushes. For a heavy door that cannot open the other way.
	std::optional<std::pair<int, int>> doorCell; // Row and column of its door, when the hinge is outside that cell.
	// Something light, like a carton. It gives way under whoever walks over it and leaves this in its place.
	std::shared_ptr<const WorldModelMesh> crushed;
	double visibleDistance = 0.0; // A small detail that is not drawn farther away. Zero for everything else. In world units.
	std::string crushSound; // Relative to the world. May be empty.
};

class WorldMap
{
public:
	using Cell = ::Cell;
	using Point2d = std::pair<double, double>;
	using TextureList = std::map<std::string, std::string>;

	// World-configured text for the bottom teletype event log. Templates may contain
	// {name} (item name) and {amount} (e.g. healed hit points) placeholders.
	struct MessageLogConfig {
		bool enabled = true;
		int maxLines = 4;
		std::string keyPickup = "Acquired {name} key";
		std::string ammoPickup = "Ammunition replenished";
		std::string healthPickup = "Health restored (+{amount})";
		std::string mapUnlocked = "Map online";
		std::string mapActorsUnlocked = "Enemy tracking online";
		std::string weaponReload = "Reloading {name}";
		std::string itemPickup = "Acquired {name}";
	};

	WorldMap() = default;

	const MessageLogConfig& messageLog() const noexcept {
		return m_messageLog;
	}

	MessageLogConfig& messageLog() noexcept {
		return m_messageLog;
	}

	// How long a full battery feeds the flashlight. Zero when it never runs out.
	double flashlightBatterySeconds() const noexcept {
		return m_flashlightBatterySeconds;
	}

	void setFlashlightBatterySeconds(double seconds) noexcept {
		m_flashlightBatterySeconds = (std::max)(0.0, seconds);
	}

	const Texture* getTexture(MapCell::TextureResourceKey key) const noexcept {
		if (key >= m_textures.size()) {
			return nullptr;
		}

		return m_textures[static_cast<size_t>(key)].get();
	}

	// Spawn position loaded with the scene, in cell coordinates.
	const Point2d& getPlayerCellPos() const noexcept {
		return m_playerCellPos;
	}

	bool hasPlayerStart() const noexcept {
		return m_hasPlayerStart;
	}

	double getPlayerFacingDegrees() const noexcept {
		return m_playerFacingDegrees;
	}

	double getPlayerTurnBaseDegPerSec() const noexcept {
		return m_playerTurnBaseDegPerSec;
	}

	double getPlayerTurnMaxDegPerSec() const noexcept {
		return m_playerTurnMaxDegPerSec;
	}

	double getPlayerTurnAccelDegPerSecSq() const noexcept {
		return m_playerTurnAccelDegPerSecSq;
	}

	// Overrides the progressive-turn feel. Non-positive arguments leave the current
	// value untouched, so a world can specify only the fields it cares about. The cap
	// is kept at least as large as the base rate.
	void setPlayerTurnConfig(
		double baseDegPerSec,
		double maxDegPerSec,
		double accelDegPerSecSq) noexcept {
		if (baseDegPerSec > 0.0) {
			m_playerTurnBaseDegPerSec = baseDegPerSec;
		}

		if (maxDegPerSec > 0.0) {
			m_playerTurnMaxDegPerSec = maxDegPerSec;
		}

		if (accelDegPerSecSq > 0.0) {
			m_playerTurnAccelDegPerSecSq = accelDegPerSecSq;
		}

		if (m_playerTurnMaxDegPerSec < m_playerTurnBaseDegPerSec) {
			m_playerTurnMaxDegPerSec = m_playerTurnBaseDegPerSec;
		}
	}

	int getRowCount() const noexcept {
		return int(m_map.size());
	}

	int getColCount() const noexcept {
		return int(m_map.empty() ? 0 : m_map[0].size());
	}

	uint32_t getCellDx() const noexcept {
		return m_cellDx;
	}

	uint32_t getCellDy() const noexcept {
		return m_cellDy;
	}

	std::vector<Cell>& operator[](uint32_t index) throw () {
		return m_map[index];
	}

	const std::vector<Cell>& operator[](uint32_t index) const throw () {
		return m_map[index];
	}


	void resizeCell(uint32_t cellDx, uint32_t cellDy) noexcept {
		m_cellDx = cellDx;
		m_cellDy = cellDy;
		m_maxX = getCellDx() * getColCount();
		m_maxY = getCellDy() * getRowCount();
	}

	void setPlayerStartCell(double xCell, double yCell, double facingDegrees) noexcept {
		m_playerCellPos.first = xCell;
		m_playerCellPos.second = yCell;
		m_playerFacingDegrees = facingDegrees;
		m_hasPlayerStart = true;
	}

	void applyTextureToPanel(
		int panelKey,
		std::shared_ptr<Texture> texture) noexcept {
		const auto key = MapCell::solidWallTexture(panelKey);
		m_frameInsets[key] = texture ? visibleFrameInset(*texture) : 0.0f;
		applyTexture(key, std::move(texture));
	}

	// Width of the frame at each side of the opening of a see-through image, as a fraction of its width.
	// Zero without an opening.
	static float visibleFrameInset(const Texture& texture) noexcept;

	void applyTexture(
		MapCell::TextureResourceKey textureKey,
		std::shared_ptr<Texture> texture) noexcept {
		if (textureKey >= m_textures.size()) {
			m_textures.resize(static_cast<size_t>(textureKey) + 1);
		}

		m_textures[static_cast<size_t>(textureKey)] = std::move(texture);
	}

	int getMaxX() const noexcept {
		return m_maxX;
	}

	int getMaxY() const noexcept {
		return m_maxY;
	}

	void set(int row, int col, Cell cellVal) {
		if (col < getColCount() && row < getRowCount())
			m_map[row][col] = cellVal;
	}

	bool setCells(const Cell* cells, uint32_t rows, uint32_t cols) {
		return setMapInfo(cells, rows, cols);
	}

	Cell cellAtWorld(double x, double y) const noexcept {
		if (x < 0.0 || y < 0.0 || x >= getMaxX() || y >= getMaxY()) {
			return 0;
		}

		const auto col = static_cast<uint32_t>(x / getCellDx());
		const auto row = static_cast<uint32_t>(y / getCellDy());
		return m_map[row][col];
	}

	bool isSolidAtWorld(double x, double y) const noexcept;

	bool isSolidCellHit(int row, int column, Cell cell) const noexcept;

	void setRampTerrain(bool enabled) noexcept { m_hasRampTerrain = enabled; }
	bool hasRampTerrain() const noexcept { return m_hasRampTerrain; }
	double groundHeightAt(double x, double y, const WorldModelMesh** supportingModel = nullptr) const noexcept;
	double floorHeightAt(double x, double y) const noexcept;
	nu::rcade::FootstepMaterial floorFootstepMaterialAt(double x, double y) const noexcept;
	void setColumns(std::vector<WorldColumn> columns) { m_columns = std::move(columns); }
	const std::vector<WorldColumn>& getColumns() const noexcept { return m_columns; }
	void setModels(std::vector<WorldModel> models);
	void setPanorama360(bool enabled) noexcept { m_panorama360 = enabled; }
	bool panorama360() const noexcept { return m_panorama360; }
	void setSolarSkyMask(MapCell::TextureKey key) noexcept { m_solarSkyMask = key; }
	MapCell::TextureKey solarSkyMask() const noexcept { return m_solarSkyMask; }

	static constexpr std::size_t kMaxDarkAreas = 8;
	void setDarkAreas(std::vector<DarkArea> areas) { m_darkAreas = std::move(areas); } // Only in the OpenGL renderer.
	const std::vector<DarkArea>& darkAreas() const noexcept { return m_darkAreas; }
	void setHaze(const WorldHaze& haze) noexcept { m_haze = haze; }
	const WorldHaze& haze() const noexcept { return m_haze; }
	void setVapors(std::vector<WorldVapor> vapors) { m_vapors = std::move(vapors); }
	const std::vector<WorldVapor>& vapors() const noexcept { return m_vapors; }
	void setBeams(std::vector<WorldBeam> beams) { m_beams = std::move(beams); }
	const std::vector<WorldBeam>& beams() const noexcept { return m_beams; }
	void setClouds(const WorldClouds& clouds) noexcept { m_clouds = clouds; }
	const WorldClouds& clouds() const noexcept { return m_clouds; }
	void setSunRays(float strength) noexcept { m_sunRays = strength; } // How well the sun shows in the air. Only in the OpenGL renderer.
	float sunRays() const noexcept { return m_sunRays; }

	// The water at a point where someone stands in it, not on something above it.
	const nu::rcade::Liquid* liquidAt(double x, double y) const noexcept;
	const std::vector<WorldModel>& getModels() const noexcept { return m_models; }

	// A model that gives way underfoot. What remains of it is a model too, and waits deep under the floor.
	struct Crushable {
		static constexpr double kFoldSeconds = 0.20; // Until the remains take its place.
		static constexpr double kSettleSeconds = 0.30; // Until they lie still.
		static constexpr double kBuriedCells = 8.0;

		std::size_t model;
		std::size_t remains;
		Point2d minimum; // Its bounds around the origin of the model, before the turn.
		Point2d maximum;
		std::optional<double> seconds; // Since somebody stepped on it.
	};

	const std::vector<Crushable>& crushables() const noexcept { return m_crushables; }
	bool isCrushed(std::size_t model) const noexcept;
	bool standsOn(const Crushable& object, Point2d point, double radius) const noexcept;
	void crush(std::size_t crushable, double secondsAgo = 0.0) noexcept;
	void advanceCrushed(double seconds) noexcept;
	using SpriteModels = std::map<std::string, std::shared_ptr<const SpriteModel>>;
	void setSpriteModels(SpriteModels models) { m_spriteModels = std::move(models); }
	const SpriteModels& getSpriteModels() const noexcept { return m_spriteModels; }
	std::shared_ptr<const SpriteModel> spriteModel(const std::string& spriteSet) const {
		const auto entry = m_spriteModels.find(spriteSet);
		return entry == m_spriteModels.end() ? nullptr : entry->second;
	}
	double modelBaseHeight(const WorldModel& model) const noexcept {
		return floorHeightAt(model.x, model.y) + model.elevation;
	}
	bool usesModelTexture(MapCell::TextureResourceKey key) const noexcept;
	// Floor corner order is northwest, southwest, southeast, northeast.
	std::array<double, 4> floorCornerHeights(int row, int column) const noexcept;
	// Test the actor's footprint along the whole move, including walls, doors, terrain edges and solid objects.
	enum class DoorPolicy { Current, PlanRoute, GuidePlan, GuideStep };
	bool blocksMovement(Point2d from, Point2d to, double radius, DoorPolicy policy = DoorPolicy::Current) const noexcept;
	// Where to step next when the frame of an open door stops a mover beside its opening.
	std::optional<Point2d> stepTowardsOpening(Point2d from, Point2d to, double radius) const noexcept;
	bool blocksLineOfSight(Point2d from, Point2d to) const noexcept;
	bool blocksAttack(Point2d from, Point2d to) const noexcept;
	// The same for a shot whose height is known: a window stops it with its glass or with the wall around it.
	bool blocksShot(Point2d from, Point2d to, double height) const noexcept;
	// Between two heights. On a level with raised floors the shot can pass over a wall, or hit the ground of a terrace.
	bool blocksShot(Point2d from, Point2d to, double fromHeight, double toHeight) const noexcept;
	// Only the walls, the columns and the ground, without the boxes around the objects.
	bool structureBlocksShot(Point2d from, Point2d to, double fromHeight, double toHeight) const noexcept;

	// Broken panes are open to shots and to the eye, but nobody walks through them.
	struct Pane {
		int row;
		int column;
		double west, east, north, south, bottom, top; // World units.
	};
	// The glass at a point of the level, unless it is broken.
	std::optional<Pane> glassAt(Point2d point, double height) const noexcept;
	// False when the glass can only crack, or is broken already.
	bool breakGlass(int row, int column);
	bool isGlassBroken(int row, int column) const noexcept;
	const std::vector<Pane>& brokenGlass() const noexcept { return m_brokenGlass; }
	enum class ActorSound { Local, Speech, Shot };
	double actorSoundGain(Point2d listener, Point2d source, ActorSound kind = ActorSound::Local) const noexcept;

	// Tests the path in the map plane. A positive radius sweeps the mover's footprint.
	bool solidWallSegmentBlocks(Point2d from, Point2d to, double radius = 0.0) const noexcept;

	bool isDoorOpenAt(int row, int column) const noexcept;

	double doorOpenAmountAt(int row, int column) const noexcept;

	// How far a leaf is turned now, in degrees.
	double leafAngle(const WorldModel& leaf) const noexcept;
	std::pair<int, int> doorCellOf(const WorldModel& leaf) const noexcept; // Row and column.

	void setDoorKeyring(const std::vector<std::string>& keys)
	{
		m_doorKeyring = keys;
	}

	struct DoorEvent {
		enum class Type {
			OpeningStarted
		};

		Type type = Type::OpeningStarted;
		int row = -1;
		int column = -1;
		nu::rcade::BlockId blockId = 0;
	};

	struct TextureLayer {
		MapCell::TextureKey base = 0;
		MapCell::TextureKey overlay = 0;
	};

	TextureLayer textureLayerForWallSpanAt(
		int row,
		int column,
		const nu::rcade::WallSpan& span,
		nu::rcade::WallFace face,
		bool internalWall = false) const noexcept;

	MapCell::TextureKey textureForWallSpanAt(
		int row,
		int column,
		const nu::rcade::WallSpan& span,
		nu::rcade::WallFace face,
		bool internalWall = false) const noexcept;

	TextureLayer transparentWallTextureLayerAt(
		int row,
		int column,
		MapCell::TextureKey fallback,
		nu::rcade::WallFace face,
		bool internalWall = false) const noexcept;

	MapCell::TextureKey transparentWallTextureAt(
		int row,
		int column,
		MapCell::TextureKey fallback,
		nu::rcade::WallFace face,
		bool internalWall = false) const noexcept;

	void updateDoors(
		double playerX,
		double playerY,
		const std::vector<Point2d>& actorPositions,
		double deltaSeconds,
		std::vector<DoorEvent>* events = nullptr) noexcept;

	void advanceDynamicTextures(double deltaSeconds) noexcept;

	void forceDoorClosingAt(int row, int column, double deltaSeconds) noexcept;
	void forceDoorOpenAt(int row, int column) noexcept;

	void setPlayerInteriorOverride(MapCell::TextureKey key, int row, int column) noexcept
	{
		m_playerInteriorOverride = key;
		m_playerInteriorRow = row;
		m_playerInteriorCol = column;
	}

	MapCell::TextureKey playerInteriorOverride() const noexcept
	{
		return m_playerInteriorOverride;
	}

	const SurfaceMaterial* surfaceMaterial(MapCell::TextureResourceKey key) const noexcept {
		const auto it = m_surfaceMaterials.find(key);
		return it == m_surfaceMaterials.end() ? nullptr : &it->second;
	}

	bool usesSurfaceTexture(MapCell::TextureResourceKey key) const noexcept {
		return surfaceMaterial(key) || std::any_of(m_surfaceMaterials.begin(), m_surfaceMaterials.end(),
			[key](const auto& entry) {
				return entry.second.normalTexture == key || entry.second.armTexture == key;
			});
	}

	void setSurfaceMaterials(std::map<MapCell::TextureResourceKey, SurfaceMaterial> materials) {
		m_surfaceMaterials = std::move(materials);
	}

	const WallMaterial* wallMaterial(MapCell::TextureResourceKey key) const noexcept {
		const auto it = m_wallMaterials.find(key);
		return it == m_wallMaterials.end() ? nullptr : &it->second;
	}

	void setWallMaterials(std::map<MapCell::TextureResourceKey, WallMaterial> materials) {
		m_wallMaterials = std::move(materials);
	}

	const TextureList& getTextureList() const noexcept {
		return m_textureList;
	}

	TextureList& getTextureList() noexcept {
		return m_textureList;
	}

	void setBlockDefinition(nu::rcade::BlockId id, nu::rcade::BlockDefinition block) {
		block.hasAnySolidSpan = false;
		block.hasAnyTransparentSpan = false;
		block.hasAnyCollidingSpan = false;
		block.hasBoundedWalls = false;
		const auto movementHeight = static_cast<int32_t>(getCellDy());
		for (const auto& span : block.walls) {
			block.hasBoundedWalls |= span.footprint.has_value();
			if (span.kind == nu::rcade::WallSpanKind::Solid) {
				block.hasAnySolidSpan = true;
			}
			else {
				block.hasAnyTransparentSpan = true;
			}

			if (span.collision && span.bottom < movementHeight) {
				block.hasAnyCollidingSpan = true;
			}
		}

		const auto hasSolidSegment = [](const nu::rcade::BlockDefinition& definition) {
			return std::any_of(definition.wallSegments.begin(), definition.wallSegments.end(),
				[](const auto& segment) { return segment.collision; });
		};
		m_solidSegmentBlockCount += static_cast<int>(hasSolidSegment(block))
			- static_cast<int>(hasSolidSegment(m_blocks[id]));
		m_blocks[id] = std::move(block);
		m_blockPresent[id] = true;
	}

	bool hasBlockDefinition(nu::rcade::BlockId id) const noexcept {
		return m_blockPresent[id];
	}

	const nu::rcade::BlockDefinition* blockDefinition(nu::rcade::BlockId id) const noexcept {
		return m_blockPresent[id] ? &m_blocks[id] : nullptr;
	}

	void setBlockId(int row, int column, nu::rcade::BlockId id) noexcept {
		if (row < 0 || column < 0 || row >= getRowCount() || column >= getColCount()) {
			return;
		}

		if (m_blockIds.size() != m_map.size()) {
			m_blockIds.assign(m_map.size(), std::vector<nu::rcade::BlockId>(m_map[0].size(), 0));
		}

		m_blockIds[row][column] = id;
		m_hasBlockIds = true;
	}

	nu::rcade::BlockId blockIdAt(int row, int column) const noexcept {
		if (!m_hasBlockIds) {
			return 0;
		}

		if (row < 0 || column < 0 || row >= int(m_blockIds.size())) {
			return 0;
		}

		const auto& blockRow = m_blockIds[row];
		if (column >= int(blockRow.size())) {
			return 0;
		}

		return blockRow[column];
	}

	const nu::rcade::BlockDefinition* blockAtCell(int row, int column) const noexcept {
		if (!m_hasBlockIds) {
			return nullptr;
		}

		return blockDefinition(blockIdAt(row, column));
	}

	const nu::rcade::BlockDefinition* blockAtWorld(double x, double y) const noexcept {
		if (!m_hasBlockIds) {
			return nullptr;
		}

		if (x < 0.0 || y < 0.0 || x >= getMaxX() || y >= getMaxY()) {
			return nullptr;
		}

		const auto col = static_cast<int>(x / getCellDx());
		const auto row = static_cast<int>(y / getCellDy());
		return blockAtCell(row, col);
	}

	bool usesBlockLayout() const noexcept {
		return m_hasBlockIds;
	}

private:
	bool setMapInfo(const Cell* array, uint32_t rows, uint32_t cols);
	bool blocksDirectPath(Point2d from, Point2d to, bool includeCollidingGlass, std::optional<double> height = {}) const noexcept;

	// On a level with raised floors, what a path meets also depends on its height: a line between two heights,
	// or the body of a mover, which is as thick as this.
	struct PathHeights {
		double from = 0.0, to = 0.0, thickness = 0.0;
	};
	PathHeights bodyHeights(Point2d from) const noexcept;
	PathHeights sightHeights(Point2d from, Point2d to) const noexcept;
	bool raisedPathBlocked(Point2d from, Point2d to, const PathHeights& heights, bool includeCollidingGlass) const noexcept;
	bool terrainBlocksPath(Point2d from, Point2d to, const PathHeights& heights) const noexcept;
	bool segmentBlocksPath(Point2d from, Point2d to, double radius, const PathHeights* heights) const noexcept;
	std::optional<Pane> paneOf(int row, int column) const noexcept;
	bool frameBlocks(int row, int column, Point2d from, Point2d to, double radius) const noexcept;
	bool cellBlocksMovement(int row, int column, Point2d from, Point2d to, double radius, const PathHeights* heights = nullptr) const noexcept;
	bool terrainStepBlocksMovement(Point2d from, Point2d to, double radius, bool planning = false) const noexcept;
	bool objectBlocksMovement(Point2d from, Point2d to, double radius, double minimumTop = 0.0, const PathHeights* heights = nullptr) const noexcept;

	struct ModelCollisionBounds {
		Point2d origin;
		Point2d minimum;
		Point2d maximum;
		double cosine;
		double sine;
		double top; // Above the floor.
		double bottom; // Of the object, from the bottom of the level.
		double height;
		double reach; // From its place to the farthest corner.
	};

	struct ModelWalkwayPlacement {
		std::shared_ptr<const WorldModelMesh> mesh;
		Point2d origin;
		double cosine, sine;
		double scale, baseHeight, topHeight;

		Point2d toLocal(Point2d world) const noexcept;
	};

	struct DoorRuntimeState {
		double openAmount = 0.0;
		double closeDelay = 0.0;
		double push = 1.0; // 1 from the south or the east, -1 from the other side.
	};

	using Row = std::vector<Cell>;
	using Matrix = std::vector<Row>;

	Matrix m_map;

	int m_cellDx = 256;
	int m_cellDy = 256;

	int m_maxX = 0;
	int m_maxY = 0;

	Point2d m_playerCellPos{ 0,0 };
	double m_playerFacingDegrees = 0.0;
	bool m_hasPlayerStart = false;

	// Progressive-turn feel (degrees/second); keep in sync with the nuRCADE.cpp
	// fallbacks and the NuRcade.Editor defaults.
	double m_playerTurnBaseDegPerSec = 90.0;
	double m_playerTurnMaxDegPerSec = 300.0;
	double m_playerTurnAccelDegPerSecSq = 360.0;

	MessageLogConfig m_messageLog;
	double m_flashlightBatterySeconds = 0.0;

	std::vector<std::shared_ptr<Texture>> m_textures =
		std::vector<std::shared_ptr<Texture>>(256);

	std::array<float, 256> m_frameInsets{};

	TextureList m_textureList;
	std::map<MapCell::TextureResourceKey, SurfaceMaterial> m_surfaceMaterials;
	std::map<MapCell::TextureResourceKey, WallMaterial> m_wallMaterials;

	nu::rcade::BlockDefinition m_blocks[256]{};
	bool m_blockPresent[256]{};
	std::vector<std::vector<nu::rcade::BlockId>> m_blockIds;
	std::vector<std::vector<DoorRuntimeState>> m_doorStates;
	std::vector<std::string> m_doorKeyring;
	std::vector<Pane> m_brokenGlass;
	bool m_hasBlockIds = false;
	bool m_hasRampTerrain = false;
	std::vector<WorldColumn> m_columns;
	std::vector<WorldModel> m_models;
	std::vector<Crushable> m_crushables;
	SpriteModels m_spriteModels;
	std::vector<ModelCollisionBounds> m_solidModelBounds;
	std::vector<ModelWalkwayPlacement> m_modelWalkways;
	int m_solidSegmentBlockCount = 0;
	bool m_panorama360 = false;
	MapCell::TextureKey m_solarSkyMask = 0;
	std::vector<DarkArea> m_darkAreas;
	WorldHaze m_haze;
	std::vector<WorldVapor> m_vapors;
	std::vector<WorldBeam> m_beams;
	WorldClouds m_clouds;
	float m_sunRays = 0.0f;
	double m_dynamicTextureTimeSeconds = 0.0;
	MapCell::TextureKey m_playerInteriorOverride = 0;
	int m_playerInteriorRow = -1;
	int m_playerInteriorCol = -1;
};


/* -------------------------------------------------------------------------- */
