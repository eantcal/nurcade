// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "ActorSystem.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr double kPi = 3.14159265358979323846;

struct PatrolDirection {
    double x = 0.0;
    double y = 0.0;
};

constexpr PatrolDirection kPatrolDirections[] = {
    { 1.0, 0.0 },
    { 0.0, 1.0 },
    { -1.0, 0.0 },
    { 0.0, -1.0 },
};

double averageCellSize(const WorldMap& map) noexcept
{
    return (static_cast<double>(map.getCellDx())
        + static_cast<double>(map.getCellDy())) * 0.5;
}

int normalizePatrolDirection(int direction) noexcept
{
    direction %= 4;
    return direction < 0 ? direction + 4 : direction;
}

int patrolDirectionFromFacing(double radians) noexcept
{
    while (radians < 0.0) {
        radians += kPi * 2.0;
    }

    while (radians >= kPi * 2.0) {
        radians -= kPi * 2.0;
    }

    return normalizePatrolDirection(
        static_cast<int>(std::floor((radians / (kPi * 0.5)) + 0.5)));
}

bool hasTransparentWallAtWorld(
    const WorldMap& map,
    double x,
    double y) noexcept
{
    if (x < 0.0 || y < 0.0 || x >= map.getMaxX() || y >= map.getMaxY()) {
        return true;
    }

    return MapCell::hasTransparentWall(map.cellAtWorld(x, y));
}

bool isInsidePatrolRadius(
    const SpriteActor& actor,
    double x,
    double y,
    double patrolRadius) noexcept
{
    if (patrolRadius <= 0.0 || !actor.hasHomePosition) {
        return true;
    }

    const auto dx = x - actor.homeX;
    const auto dy = y - actor.homeY;
    return std::sqrt(dx * dx + dy * dy) <= patrolRadius;
}

bool canOccupyPatrolPosition(
    const Sprite& sprite,
    const WorldMap& map,
    const SpriteActor& actor,
    double x,
    double y,
    double patrolRadius) noexcept
{
    const auto radius = std::max(0.0, sprite.collisionRadius);
    const std::pair<double, double> samples[] = {
        { x, y },
        { x - radius, y },
        { x + radius, y },
        { x, y - radius },
        { x, y + radius },
    };

    for (const auto& sample : samples) {
        if (!isInsidePatrolRadius(actor, sample.first, sample.second, patrolRadius)
            || hasTransparentWallAtWorld(map, sample.first, sample.second)) {
            return false;
        }
    }

    return actorTactics::mayStep(actor, sprite, map, { x, y }) && !map.blocksMovement({ sprite.x, sprite.y }, { x, y }, radius);
}

void setSpriteFacingFromPatrolDirection(
    Sprite& sprite,
    int direction) noexcept
{
    const auto& vector = kPatrolDirections[normalizePatrolDirection(direction)];
    sprite.facingRadians = std::atan2(vector.y, vector.x);
    if (sprite.facingRadians < 0.0) {
        sprite.facingRadians += kPi * 2.0;
    }
}

void advanceDeadActor(SpriteActor& actor, Sprite& sprite, double deltaSeconds) noexcept
{
    actor.dead = true;
    actor.state = ActorState::Idle;

    if (!actor.deathAnimationStarted) {
        if (!sprite.setAnimation("death")) {
            sprite.visible = false;
            return;
        }

        actor.deathAnimationStarted = true;
    }

    sprite.advanceAnimation(deltaSeconds);
}
}

void ActorSystem::update(
    const Player& player,
    SpriteCollection& sprites,
    const WorldMap& map,
    std::vector<SpriteActor>& actors,
    double deltaSeconds) const noexcept
{
    if (deltaSeconds <= 0.0) {
        return;
    }

    bool routeBudget = true; // At most one route per step, so that a crowd costs no more than one actor.
    const ActorScene scene{ player, map, sprites };
    for (std::size_t index = 0; index < actors.size(); ++index) {
        auto& actor = actors[index];
        actor.attackCooldownRemaining =
            std::max(0.0, actor.attackCooldownRemaining - deltaSeconds);
        actor.attackHoldSecondsRemaining =
            std::max(0.0, actor.attackHoldSecondsRemaining - deltaSeconds);
        actor.noiseAlertSecondsRemaining =
            std::max(0.0, actor.noiseAlertSecondsRemaining - deltaSeconds);
        auto* body = sprites.get(actor.spriteIndex);
        // Plant the feet and commit to the original heading until the strike finishes.
        if (actor.swing != SpriteActor::Swing::Ready) {
            if (body && body->visible && body->activeAnimation == "attack" && body->timedMeleeClip()
                && !actor.dead && (actor.maxHealth <= 0.0 || actor.health > 0.0)) {
                body->advanceAnimation(deltaSeconds);
                body->advanceModelMotion(deltaSeconds);
                continue;
            }
            actor.swing = SpriteActor::Swing::Ready;
        }
        const bool thinks = actor.mind.enabled && body && body->visible && !actor.dead
            && (actor.maxHealth <= 0.0 || actor.health > 0.0);
        if (!thinks || !actorTactics::update(scene, actors, index, deltaSeconds, routeBudget)) {
            updateChasingActor(player, sprites, map, actor, deltaSeconds);
        }
        if (auto* sprite = sprites.get(actor.spriteIndex)) {
            sprite->advanceModelMotion(deltaSeconds);
        }
    }
}

void ActorSystem::updateChasingActor(
    const Player& player,
    SpriteCollection& sprites,
    const WorldMap& map,
    SpriteActor& actor,
    double deltaSeconds) const noexcept
{
    auto* sprite = sprites.get(actor.spriteIndex);
    if (sprite == nullptr || !sprite->visible) {
        actor.state = ActorState::Idle;
        return;
    }

    if (actor.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0)) {
        advanceDeadActor(actor, *sprite, deltaSeconds);
        return;
    }

    if (!actor.hasHomePosition) {
        actor.homeX = sprite->x;
        actor.homeY = sprite->y;
        actor.hasHomePosition = true;
        actor.patrolDirection = patrolDirectionFromFacing(sprite->facingRadians);
    }

    const auto playerX = static_cast<double>(player.getX());
    const auto playerY = static_cast<double>(player.getY());
    const auto cellSize = averageCellSize(map);
    const auto detectionRadius =
        std::max(0.0, actor.detectionRadiusCells) * cellSize;
    const auto patrolRadius =
        std::max(0.0, actor.patrolRadiusCells) * cellSize;
    const auto hysteresis =
        std::max(0.0, actor.engagementHysteresisCells) * cellSize;
    const auto stoppingDistance =
        std::max(0.0, actor.stoppingDistanceCells) * cellSize;
    const auto dx = playerX - sprite->x;
    const auto dy = playerY - sprite->y;
    const auto distance = std::sqrt(dx * dx + dy * dy);
    const auto noiseAlertRadius =
        std::max(0.0, actor.noiseAlertRadiusCells) * cellSize;
    const auto noiseAlertActive = actor.noiseAlertSecondsRemaining > 0.0
        && (noiseAlertRadius <= 0.0 || distance <= noiseAlertRadius);

    const auto playerHomeDx = playerX - actor.homeX;
    const auto playerHomeDy = playerY - actor.homeY;
    const auto playerHomeDistance =
        std::sqrt(playerHomeDx * playerHomeDx + playerHomeDy * playerHomeDy);
    const auto spriteHomeDx = sprite->x - actor.homeX;
    const auto spriteHomeDy = sprite->y - actor.homeY;
    const auto spriteHomeDistance =
        std::sqrt(spriteHomeDx * spriteHomeDx + spriteHomeDy * spriteHomeDy);

    const auto actionEnterRadius = patrolRadius > 0.0
        ? patrolRadius
        : detectionRadius;
    const auto actionExitRadius = actionEnterRadius + hysteresis;
    const auto playerCanStartChase = actionEnterRadius <= 0.0
        || playerHomeDistance <= actionEnterRadius;
    const auto playerCanKeepChase = actionExitRadius <= 0.0
        || playerHomeDistance <= actionExitRadius;
    const auto actorOutsidePatrolRadius = patrolRadius > 0.0
        && spriteHomeDistance > patrolRadius + hysteresis;

    if (actorOutsidePatrolRadius && !noiseAlertActive) {
        actor.state = ActorState::Returning;
        if (!moveActorToward(
                sprites,
                map,
                actor,
                actor.homeX,
                actor.homeY,
                cellSize * 0.05,
                deltaSeconds)) {
            actor.state = ActorState::Idle;
            sprite->setAnimationOrFallback("idle", "");
            sprite->advanceAnimation(deltaSeconds);
        }
        return;
    }

    if (!actor.chasePlayer || actor.mind.enabled) {
        if (actor.patrolCircuit
            && updatePatrolActor(sprites, map, actor, deltaSeconds)) {
            return;
        }

        actor.state = ActorState::Idle;
        sprite->setAnimationOrFallback("idle", "");
        sprite->advanceAnimation(deltaSeconds);
        return;
    }

    if (distance <= 0.000001) {
        actor.state = ActorState::Idle;
        sprite->setAnimationOrFallback("idle", "");
        sprite->advanceAnimation(deltaSeconds);
        return;
    }

    if (actor.rangedAttack
        && (actor.attackBurstShotsRemaining > 0
            || actor.attackHoldSecondsRemaining > 0.0)) {
        actor.state = ActorState::Attacking;
        sprite->facingRadians = std::atan2(dy, dx);
        if (sprite->facingRadians < 0.0) {
            sprite->facingRadians += kPi * 2.0;
        }

        sprite->setAnimationOrFallback("attack", "idle");
        sprite->advanceAnimation(deltaSeconds);
        return;
    }

    const auto engageRadius = detectionRadius;
    const auto disengageRadius = engageRadius + hysteresis;
    const auto visible = actor.attackDamage > 0.0
        ? !map.blocksAttack({ sprite->x, sprite->y }, { playerX, playerY })
        : !map.solidWallSegmentBlocks({ sprite->x, sprite->y }, { playerX, playerY });
    const auto shouldStartChase = noiseAlertActive
        || (playerCanStartChase
        && visible
        && (engageRadius <= 0.0 || distance <= engageRadius));
    const auto shouldKeepNoiseChase =
        noiseAlertActive && playerCanKeepChase;
    const auto shouldKeepChase =
        shouldKeepNoiseChase
        || ((actor.state == ActorState::Chasing || actor.state == ActorState::Attacking)
        && playerCanKeepChase
        && visible
        && (engageRadius <= 0.0 || distance <= disengageRadius));

    if (!shouldStartChase && !shouldKeepChase) {
        if (actor.patrolCircuit
            && updatePatrolActor(sprites, map, actor, deltaSeconds)) {
            return;
        }

        actor.state = ActorState::Idle;
        sprite->setAnimationOrFallback("idle", "");
        sprite->advanceAnimation(deltaSeconds);
        return;
    }

    if (stoppingDistance > 0.0 && distance <= stoppingDistance) {
        actor.state = ActorState::Idle;
        sprite->facingRadians = std::atan2(dy, dx);
        if (sprite->facingRadians < 0.0) {
            sprite->facingRadians += kPi * 2.0;
        }
        sprite->setAnimationOrFallback(!actor.rangedAttack && sprite->timedMeleeClip() ? "idle" : "attack", "idle");
        sprite->advanceAnimation(deltaSeconds);
        return;
    }

    actor.state = ActorState::Chasing;
    if (!moveActorToward(
            sprites,
            map,
            actor,
            playerX,
            playerY,
            stoppingDistance,
            deltaSeconds)) {
        actor.state = ActorState::Idle;
        sprite->setAnimationOrFallback("idle", "");
    }
}

bool ActorSystem::updatePatrolActor(
    SpriteCollection& sprites,
    const WorldMap& map,
    SpriteActor& actor,
    double deltaSeconds) const noexcept
{
    auto* sprite = sprites.get(actor.spriteIndex);
    if (sprite == nullptr || !sprite->visible) {
        return false;
    }

    const auto cellSize = averageCellSize(map);
    const auto patrolRadius =
        std::max(0.0, actor.patrolRadiusCells) * cellSize;
    const auto step =
        std::max(0.0, actor.speedCellsPerSecond) * cellSize * deltaSeconds;
    if (step <= 0.0) {
        return false;
    }

    const auto lookAhead = step
        + std::max(sprite->collisionRadius, cellSize * 0.28);
    const auto currentDirection = normalizePatrolDirection(actor.patrolDirection);
    const int candidateDirections[] = {
        currentDirection,
        normalizePatrolDirection(currentDirection + 1),
        normalizePatrolDirection(currentDirection - 1),
        normalizePatrolDirection(currentDirection + 2),
    };

    for (const auto direction : candidateDirections) {
        const auto& vector = kPatrolDirections[direction];
        const auto probeX = sprite->x + vector.x * lookAhead;
        const auto probeY = sprite->y + vector.y * lookAhead;
        if (!canOccupyPatrolPosition(
                *sprite,
                map,
                actor,
                probeX,
                probeY,
                patrolRadius)) {
            continue;
        }

        const auto targetX = sprite->x + vector.x * step;
        const auto targetY = sprite->y + vector.y * step;
        if (!canOccupyPatrolPosition(
                *sprite,
                map,
                actor,
                targetX,
                targetY,
                patrolRadius)) {
            continue;
        }

        if (!sprites.move(
            actor.spriteIndex,
            vector.x * step,
            vector.y * step,
            map,
            SpriteCollection::CollisionMode::BlockSolidWalls)) {
            continue;
        }

        actor.patrolDirection = direction;
        actor.state = ActorState::Patrolling;
        setSpriteFacingFromPatrolDirection(*sprite, direction);
        sprite->setAnimationOrFallback("walk", "idle");
        sprite->advanceAnimation(deltaSeconds);
        return true;
    }

    actor.state = ActorState::Idle;
    sprite->setAnimationOrFallback("idle", "");
    sprite->advanceAnimation(deltaSeconds);
    return false;
}

bool ActorSystem::moveActorToward(
    SpriteCollection& sprites,
    const WorldMap& map,
    SpriteActor& actor,
    double targetX,
    double targetY,
    double stoppingDistance,
    double deltaSeconds) const noexcept
{
    auto* sprite = sprites.get(actor.spriteIndex);
    if (sprite == nullptr || !sprite->visible) {
        return false;
    }

    const auto dx = targetX - sprite->x;
    const auto dy = targetY - sprite->y;
    const auto distance = std::sqrt(dx * dx + dy * dy);
    if (distance <= std::max(0.000001, stoppingDistance)) {
        return false;
    }

    sprite->facingRadians = std::atan2(dy, dx);
    if (sprite->facingRadians < 0.0) {
        sprite->facingRadians += kPi * 2.0;
    }

    const auto cellSize = averageCellSize(map);
    const auto maxStep =
        std::max(0.0, actor.speedCellsPerSecond) * cellSize * deltaSeconds;
    if (maxStep <= 0.0) {
        return false;
    }

    const auto step = std::min(maxStep, distance - stoppingDistance);
    const auto moveX = dx / distance * step;
    const auto moveY = dy / distance * step;
    // Legacy pass-through is reserved for non-combat actors.
    const auto collisionMode = (actor.collidesWithWorld || actor.attackDamage > 0.0)
        ? SpriteCollection::CollisionMode::BlockSolidWalls
        : SpriteCollection::CollisionMode::PassThroughWalls;
    const auto move = [&](double x, double y) {
        return actorTactics::mayStep(actor, *sprite, map, { sprite->x + x, sprite->y + y })
            && sprites.move(actor.spriteIndex, x, y, map, collisionMode);
    };

    sprite->setAnimationOrFallback("walk", "idle");
    sprite->advanceAnimation(deltaSeconds);
    if (move(moveX, moveY)) {
        return true;
    }

    auto moved = false;
    if (moveX != 0.0) {
        moved = move(moveX, 0.0);
    }

    if (moveY != 0.0) {
        moved = move(0.0, moveY) || moved;
    }

    if (!moved) {
        sprite->setAnimationOrFallback("idle", "");
    }

    return moved;
}
