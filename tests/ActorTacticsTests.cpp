// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "ActorSystem.h"
#include "ActorTactics.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldJsonLoader.h"
#include "WorldMap.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace {

constexpr double kCell = 64.0;
constexpr double kStep = 1.0 / 60.0;

class ActorTacticsTests : public testing::Test {
protected:
    // '#' is a wall. Every other character is free.
    void build(const std::vector<std::string>& rows)
    {
        std::vector<Cell> cells;
        for (const auto& row : rows) {
            for (const auto c : row) {
                cells.push_back(c == '#' ? 1ULL : 0ULL);
            }
        }
        ASSERT_TRUE(map.setCells(cells.data(), static_cast<int>(rows.size()), static_cast<int>(rows.front().size())));
        map.resizeCell(static_cast<uint32_t>(kCell), static_cast<uint32_t>(kCell));
    }

    std::size_t add(double column, double row, double facing, bool ranged)
    {
        Sprite sprite;
        sprite.x = column * kCell;
        sprite.y = row * kCell;
        sprite.facingRadians = facing;
        sprite.collisionRadius = 0.2 * kCell;
        sprite.solidBody = true;
        for (const auto* name : { "idle", "walk", "attack", "death" }) {
            sprite.animations.emplace_back(name, DirectionalSpriteFrames({ { 1 } }),
                std::vector<DirectionalSpriteFrames>{}, 100.0, true);
        }
        SpriteActor actor;
        actor.spriteIndex = sprites.add(sprite);
        actor.homeX = sprite.x;
        actor.homeY = sprite.y;
        actor.hasHomePosition = true;
        actor.speedCellsPerSecond = 1.0;
        actor.detectionRadiusCells = 5.0;
        actor.patrolRadiusCells = 6.0;
        actor.stoppingDistanceCells = 0.6;
        actor.maxHealth = actor.health = 100.0;
        actor.attackDamage = 10.0;
        actor.rangedAttack = ranged;
        actor.attackRangeCells = ranged ? 5.0 : 0.0;
        actor.mind.enabled = true;
        actor.mind.random = 7;
        actor.mind.homeFacing = facing;
        actors.push_back(actor);
        return actors.size() - 1;
    }

    void place(double column, double row)
    {
        player.setPos({ static_cast<int>(column * kCell), static_cast<int>(row * kCell) });
    }

    void run(double seconds)
    {
        for (int step = 0; step < std::lround(seconds / kStep); ++step) {
            ActorSystem{}.update(player, sprites, map, actors, kStep);
        }
    }

    double away(std::size_t index) const
    {
        const auto& sprite = sprites.all()[index];
        return std::hypot(sprite.x - player.getX(), sprite.y - player.getY()) / kCell;
    }

    WorldMap map;
    Player player{ 0, 0, 60, 320, 200 };
    SpriteCollection sprites;
    std::vector<SpriteActor> actors;
};

const std::vector<std::string> kHall(9, std::string(12, '.'));

} // namespace

TEST_F(ActorTacticsTests, SeeingThePlayerTakesAMoment)
{
    build(kHall);
    place(6.5, 4.5);
    add(2.5, 4.5, 0.0, false);
    run(0.1);
    EXPECT_FALSE(actors[0].mind.engaged);
    run(1.0);
    EXPECT_TRUE(actors[0].mind.engaged);
    EXPECT_LT(away(0), 3.9);
}

TEST_F(ActorTacticsTests, ThePlayerCanSneakUpFromBehind)
{
    build(kHall);
    place(6.5, 4.5);
    add(2.5, 4.5, std::numbers::pi, false);
    run(2.0);
    EXPECT_FALSE(actors[0].mind.engaged);
    place(4.0, 4.5);
    run(2.0);
    EXPECT_TRUE(actors[0].mind.engaged);
}

TEST_F(ActorTacticsTests, AHuntWalksAroundTheWallToTheLastKnownPosition)
{
    build({
        "...........",
        "...........",
        "....#......",
        "....#......",
        "....#......",
        "....#......",
        "...........",
        "...........",
    });
    add(2.5, 3.5, 0.0, false);
    place(7.5, 3.5);
    actorTactics::alert(actors[0], { player.getX(), player.getY() });
    run(9.0);
    EXPECT_LT(away(0), 1.0);
}

TEST_F(ActorTacticsTests, NobodyLeavesTheArea)
{
    build(std::vector<std::string>(8, std::string(12, '.')));
    add(2.5, 3.5, 0.0, false);
    actors[0].area = { 1.0 * kCell, 1.0 * kCell, 5.0 * kCell, 7.0 * kCell };
    place(9.5, 3.5);
    for (int i = 0; i < 20; ++i) {
        actorTactics::alert(actors[0], { player.getX(), player.getY() });
        run(0.5);
        ASSERT_LE(sprites.all()[0].x, 4.81 * kCell);
    }
    EXPECT_GT(sprites.all()[0].x, 4.0 * kCell); // It came as close as it may.
}

TEST_F(ActorTacticsTests, NobodyJumpsFromARampartToReachThePlayer)
{
    // A rampart one cell high with stairs at its east end, and the ground south of it.
    std::string cells;
    for (const auto* row : { R"(["02","02","02","02","02"])", R"(["02","02","02","02","02"])", R"(["00","00","01","03","02"])",
             R"(["00","00","00","00","00"])", R"(["00","00","00","00","00"])" }) {
        cells += (cells.empty() ? "" : ",") + std::string(row);
    }
    const auto loaded = WorldJsonLoader{}.loadFromString(R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 5, "rows": 5, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "ground.png"}},
        "blocks": {
            "00": {"floor": {"texture": "01", "height": 0}},
            "01": {"floor": {"texture": "01", "height": 0}, "ramp": {"uphill": "east", "rise": 32}},
            "02": {"floor": {"texture": "01", "height": 64}},
            "03": {"floor": {"texture": "01", "height": 32}, "ramp": {"uphill": "east", "rise": 32}}
        },
        "cells": [)" + cells + "]}", map);
    ASSERT_TRUE(loaded.success) << testing::PrintToString(loaded.errors);
    add(0.7, 1.0, 0.0, false);
    place(0.7, 3.6);
    auto height = map.floorHeightAt(sprites.all()[0].x, sprites.all()[0].y);
    ASSERT_EQ(height, 64.0);
    for (int step = 0; step < 1800; ++step) {
        actorTactics::alert(actors[0], { player.getX(), player.getY() });
        run(kStep);
        const auto now = map.floorHeightAt(sprites.all()[0].x, sprites.all()[0].y);
        ASSERT_LE(height - now, 16.0) << "It fell at " << sprites.all()[0].x / kCell << ", " << sprites.all()[0].y / kCell;
        height = now;
    }
    EXPECT_LT(away(0), 1.0) << "It took the stairs.";
}

TEST_F(ActorTacticsTests, WithoutATraceTheActorGoesBackHome)
{
    build(kHall);
    add(2.5, 4.5, 0.5, false);
    actors[0].detectionRadiusCells = 2.0;
    place(11.5, 0.5);
    actorTactics::alert(actors[0], { 5.5 * kCell, 4.5 * kCell });
    run(4.0);
    EXPECT_GT(sprites.all()[0].x, 4.5 * kCell);
    run(14.0);
    EXPECT_FALSE(actors[0].mind.engaged);
    EXPECT_NEAR(sprites.all()[0].x, 2.5 * kCell, 0.2 * kCell);
    EXPECT_NEAR(std::remainder(sprites.all()[0].facingRadians - 0.5, 2.0 * std::numbers::pi), 0.0, 1e-6);
}

TEST_F(ActorTacticsTests, TheFirstToSeeThePlayerWarnsItsCompanions)
{
    build(kHall);
    place(6.5, 4.5);
    add(4.5, 4.5, 0.0, false);
    add(2.5, 6.5, std::numbers::pi, false);
    run(1.5);
    EXPECT_TRUE(actors[0].mind.engaged);
    EXPECT_TRUE(actors[1].mind.engaged);
}

TEST_F(ActorTacticsTests, ShootersKeepTheirDistanceAndDoNotStandStill)
{
    build(kHall);
    place(6.5, 4.5);
    add(5.7, 4.5, 0.0, true);
    actorTactics::alert(actors[0], { player.getX(), player.getY() });
    run(4.0);
    EXPECT_GT(away(0), 0.95);
    EXPECT_LT(away(0), 5.0);
    const auto& sprite = sprites.all()[0];
    double walked = 0.0;
    for (int i = 0; i < 300; ++i) {
        const auto x = sprite.x, y = sprite.y;
        run(kStep);
        walked += std::hypot(sprite.x - x, sprite.y - y) / kCell;
        const auto aim = std::atan2(player.getY() - sprite.y, player.getX() - sprite.x);
        EXPECT_NEAR(std::remainder(sprite.facingRadians - aim, 2.0 * std::numbers::pi), 0.0, 0.1);
    }
    EXPECT_GT(walked, 0.8);
}

TEST_F(ActorTacticsTests, NobodyShootsThroughACompanion)
{
    build(kHall);
    place(8.5, 4.5);
    add(4.5, 4.5, 0.0, true);
    add(6.0, 4.5, 0.0, false);
    for (auto& actor : actors) {
        actorTactics::alert(actor, { player.getX(), player.getY() });
        actor.speedCellsPerSecond = 0.0;
    }
    run(kStep);
    EXPECT_FALSE(actorTactics::mayShoot(actors, actors[0]));
    actors[1].dead = true;
    run(kStep);
    EXPECT_TRUE(actorTactics::mayShoot(actors, actors[0]));
}

TEST_F(ActorTacticsTests, OnlyTwoOpenFireAtTheSameTime)
{
    build(kHall);
    place(6.5, 4.5);
    for (const auto row : { 1.5, 4.5, 7.5 }) {
        add(3.5, row, 0.0, true);
        actorTactics::alert(actors.back(), { player.getX(), player.getY() });
    }
    EXPECT_TRUE(actorTactics::mayShoot(actors, actors[2]));
    actors[0].attackBurstShotsRemaining = actors[1].attackBurstShotsRemaining = 1;
    EXPECT_FALSE(actorTactics::mayShoot(actors, actors[2]));
    EXPECT_TRUE(actorTactics::mayShoot(actors, actors[0]));
}
