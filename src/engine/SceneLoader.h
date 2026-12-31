// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "ActorLauncher.h"
#include "Difficulty.h"

#include <nlohmann/json_fwd.hpp>
#include <array>
#include <optional>
#include <string>
#include <vector>

class SceneLoader {
public:
	struct SpriteInstance {
		// Empty for top-level sprites; otherwise identifies the owning world layer.
		std::string layerId;
		std::string name;
		std::string spriteSet;
		double xCell = 0.0;
		double yCell = 0.0;
		double facingDegrees = 0.0;
		double scaleCells = 1.0;
		double verticalOffsetCells = 0.0;
		double collisionRadiusCells = 0.0;
		bool visible = true;
		bool passThroughWalls = false;
		bool chasePlayer = false;
		double speedCellsPerSecond = 0.0;
		double detectionRadiusCells = 0.0;
		double patrolRadiusCells = 0.0;
		std::optional<std::array<double, 4>> area; // Left, top, right and bottom, in cells. The actor never leaves it.
		double engagementHysteresisCells = 0.5;
		bool patrolCircuit = false;
		double stoppingDistanceCells = 0.0;
		double maxHealth = 0.0;
		double health = 0.0;
		double attackDamage = 0.0;
		bool rangedAttack = false;
		double projectileSpeedCells = 0.0; // Shoots plasma that flies. Zero for rounds that hit at once.
		double attackRangeCells = 0.0;
		double attackCooldownSeconds = 1.0;
		double attackFovDegrees = 70.0;
		int attackBurstShots = 3;
		double attackBurstPauseSeconds = 1.2;
		double missileDamage = 0.0; // Also launches missiles, unless zero.
		double missileSpeedCells = 6.0;
		double missileBlastCells = 1.5;
		Difficulty fromDifficulty = Difficulty::Tourist; // Easier games leave it out.
		double missileIntervalSeconds = 6.0;
		ActorLauncher launcher;
		double pickupHealth = 0.0;
		bool unlocksMap = false;
		bool savePoint = false;
		std::string recording; // What the guide shows once the player has it. One of the "recordings" of the world.
		bool fixed = false; // Whoever reads the recording leaves it where it is.
		std::string pickupWeapon;
		std::string portal; // Name of the sprite that keeps this one's passage open.
		bool explosive = false;
		double explosiveHitPoints = 45.0;
		double explosionRadiusCells = 0.0;
		double explosionDamage = 0.0;
		double explosionScaleCells = 1.5;
		std::string explosionSpriteSet;
		std::string destroyedSpriteSet;
		double destroyedScaleCells = 0.55;
		std::string damageResponseType;
		double damageResponseHitPoints = 0.0;
		std::string damageResponseEffectSpriteSet;
		std::string damageResponseEffectAnimation;
		double damageResponseEffectScaleCells = 1.5;
		std::string damageResponseDestroyedSpriteSet;
		double damageResponseDestroyedScaleCells = 0.55;
		std::string damageResponseSound;
		double damageResponseRadiusCells = 0.0;
		double damageResponseDamage = 0.0;
	};

	struct PlayerStart {
		double xCell = 1.5;
		double yCell = 1.5;
		double facingDegrees = 0.0;
	};

	struct CombatStats {
		double maxHealth = 100.0;
		double health = 100.0;
	};

	struct PlayerWeapon {
		std::string file;
		bool visible = true;
		bool unlocked = true;
		double screenHeightFraction = 0.0;
		int initialAmmo = -1; // Rounds at the first pickup. Negative keeps those of the weapon.
	};

	struct BackgroundMusic {
		std::string file;
		bool enabled = true;
		bool loop = true;
		int volumePercent = 80;
	};

	struct Scene {
		std::string projectName;
		std::string worldFile;
		std::string activeLayerId;
		std::string textureRoot = ".";
		double brightness = 1.0;
		double depthShading = 100.0;
		bool hasPlayerStart = false;
		PlayerStart playerStart;
		CombatStats playerStats;
		PlayerWeapon playerWeapon;
		std::vector<PlayerWeapon> playerWeapons;
		PlayerWeapon unarmedWeapon; // In use while the player has no weapon. May have no file.
		BackgroundMusic backgroundMusic;
		std::vector<std::string> spriteSets;
		std::vector<SpriteInstance> spriteInstances;
	};

	struct Result {
		bool success = false;
		Scene scene;
		std::vector<std::string> errors;
	};

	Result loadFromDocument(const nlohmann::json& document, const std::string& layerId) const;
	Result loadFromFile(
		const std::string& projectPath,
		const std::string& layerId = std::string()) const;
};
