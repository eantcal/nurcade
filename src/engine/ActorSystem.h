// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "ActorLauncher.h"
#include "ActorTactics.h"
#include "BodyFall.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <stop_token>
#include <vector>

class Player;
class SpriteCollection;
class WorldMap;

enum class ActorState {
    Idle,
    Patrolling,
    Chasing,
    Returning,
    Attacking
};

struct SpriteActor {
    size_t spriteIndex = 0;
    std::string persistenceKey;
    ActorState state = ActorState::Idle;
    double homeX = 0.0;
    double homeY = 0.0;
    bool hasHomePosition = false;
    double speedCellsPerSecond = 0.0;
    double detectionRadiusCells = 0.0;
    double patrolRadiusCells = 0.0;
    std::optional<std::array<double, 4>> area; // Left, top, right and bottom, in world units. It never leaves it.
    double engagementHysteresisCells = 0.5;
    bool patrolCircuit = false;
    bool chasePlayer = true;
    int patrolDirection = 0;
    double stoppingDistanceCells = 0.0;
    bool collidesWithWorld = true;
    double maxHealth = 0.0;
    double health = 0.0;
    double attackDamage = 0.0;
    bool rangedAttack = false;
    double projectileSpeedCells = 0.0; // Shoots plasma that flies. Zero for rounds that hit at once.
    double attackRangeCells = 0.0;
    double attackCooldownSeconds = 1.0;
    double attackFovDegrees = 70.0;
    enum class Swing { Ready, Windup, Recovery };
    Swing swing = Swing::Ready;
    double attackCooldownRemaining = 0.0;
    int attackBurstShots = 3;
    int attackBurstShotsRemaining = 0;
    double attackBurstPauseSeconds = 1.2;
    double missileDamage = 0.0; // Also launches missiles, unless zero.
    double missileSpeedCells = 6.0;
    double missileBlastCells = 1.5;
    double missileIntervalSeconds = 6.0;
    double missileSecondsRemaining = 0.0; // Until the next one.
    ActorLauncher launcher;
    double launcherSecondsRemaining = 0.0; // Until the next shot.
    std::size_t nextMuzzle = 0;
    double attackHoldSecondsRemaining = 0.0;
    double noiseAlertSecondsRemaining = 0.0;
    double noiseAlertRadiusCells = 0.0;
    ActorMind mind; // Without one, the actor simply walks toward the player in sight.
    // Somebody who can be hurt, but is no enemy.
    bool harmless() const noexcept
    {
        return !chasePlayer && attackDamage <= 0.0 && missileDamage <= 0.0 && launcher.damage <= 0.0;
    }
    bool dead = false;
    bool deathAnimationStarted = false;
    std::optional<BodyFall> fall; // Over a parapet, or away from a wall.
    double voiceSecondsRemaining = 0.0; // Until the next line. The first update picks a random delay.
    double alertSecondsRemaining = 0.0; // Keeps the actor from roaring again soon after losing sight of the player.
    double hurtSoundSecondsRemaining = 0.0;
    std::stop_source soundStop;
    std::stop_source shotStop; // Gunfire remains audible beyond the local voice and footstep radius.
    std::size_t nextWalkSoundFrame = 0; // Absolute frame within the current walking sequence.
};

// The level that actors live in.
struct ActorScene {
    const Player& player;
    const WorldMap& map;
    SpriteCollection& sprites;
};

class ActorSystem {
public:
    void update(
        const Player& player,
        SpriteCollection& sprites,
        const WorldMap& map,
        std::vector<SpriteActor>& actors,
        double deltaSeconds) const noexcept;

private:
    void updateChasingActor(
        const Player& player,
        SpriteCollection& sprites,
        const WorldMap& map,
        SpriteActor& actor,
        double deltaSeconds) const noexcept;

    bool updatePatrolActor(
        SpriteCollection& sprites,
        const WorldMap& map,
        SpriteActor& actor,
        double deltaSeconds) const noexcept;

    bool moveActorToward(
        SpriteCollection& sprites,
        const WorldMap& map,
        SpriteActor& actor,
        double targetX,
        double targetY,
        double stoppingDistance,
        double deltaSeconds) const noexcept;
};
