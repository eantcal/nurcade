// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "ActorTactics.h"

#include "ActorSystem.h"
#include "GuideRoute.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace {

using Point = ActorMind::Point;

constexpr double kPi = std::numbers::pi;
constexpr double kForgetSeconds = 12.0;
constexpr double kSearchSeconds = 4.5;
constexpr double kPursuitCells = 3.5; // How far a chase may leave the patrol area.
constexpr double kTerritoryMarginCells = 1.5; // A player just outside the patrol area is still noticed.
constexpr double kWarningCells = 5.0;
constexpr int kShootersAtOnce = 2;

double distance(Point a, Point b) noexcept { return std::hypot(a.first - b.first, a.second - b.second); }
double angleOf(Point from, Point to) noexcept { return std::atan2(to.second - from.second, to.first - from.first); }
double turn(double from, double to) noexcept { return std::remainder(to - from, 2.0 * kPi); }

double cellSizeOf(const WorldMap& map) noexcept
{
    return 0.5 * (static_cast<double>(map.getCellDx()) + static_cast<double>(map.getCellDy()));
}

// Repeatable, so that a level behaves the same way in every run.
double randomUnit(ActorMind& mind) noexcept
{
    mind.random = mind.random * 1664525u + 1013904223u;
    return static_cast<double>(mind.random >> 8) / 16777216.0;
}

double distanceToSegment(Point p, Point a, Point b) noexcept
{
    const auto dx = b.first - a.first, dy = b.second - a.second;
    const auto length = dx * dx + dy * dy;
    const auto t = length > 0.0
        ? std::clamp(((p.first - a.first) * dx + (p.second - a.second) * dy) / length, 0.0, 1.0) : 0.0;
    return distance(p, { a.first + dx * t, a.second + dy * t });
}

constexpr double kLedge = 0.25; // A lower floor than this next to the feet, in cells. Stairs fall less.

bool onFloor(const SpriteActor& actor, const Sprite& sprite, const WorldMap& map, Point at) noexcept
{
    // The body is wider than what it collides with.
    const auto reach = (std::max)(sprite.collisionRadius, sprite.scale * 0.36);
    if (actor.area) {
        const auto& [left, top, right, bottom] = *actor.area;
        if (at.first < left + reach || at.first > right - reach || at.second < top + reach || at.second > bottom - reach) {
            return false;
        }
    }
    if (!map.hasRampTerrain()) {
        return true;
    }
    const auto lowest = map.floorHeightAt(at.first, at.second) - kLedge * cellSizeOf(map);
    for (int i = 0; i < 8; ++i) {
        const auto angle = i * kPi / 4.0;
        if (map.floorHeightAt(at.first + std::cos(angle) * reach, at.second + std::sin(angle) * reach) < lowest) {
            return false;
        }
    }
    return true;
}

bool alive(const SpriteActor& actor) noexcept
{
    return !actor.dead && (actor.maxHealth <= 0.0 || actor.health > 0.0);
}

void face(Sprite& sprite, double radians) noexcept
{
    sprite.facingRadians = radians < 0.0 ? radians + 2.0 * kPi : radians;
}

struct Thinker {
    const ActorScene& scene;
    std::vector<SpriteActor>& actors;
    SpriteActor& actor;
    ActorMind& mind;
    Sprite& sprite;
    double delta;
    bool& routeBudget;
    double cell = cellSizeOf(scene.map);
    Point player{ static_cast<double>(scene.player.getX()), static_cast<double>(scene.player.getY()) };
    Point home{ actor.homeX, actor.homeY };

    Point position() const { return { sprite.x, sprite.y }; }
    double healthShare() const { return actor.maxHealth > 0.0 ? actor.health / actor.maxHealth : 1.0; }

    template<class Visit>
    void eachCompanion(Visit visit) const
    {
        for (auto& other : actors) {
            const auto* body = &other != &actor && other.mind.enabled && alive(other)
                ? scene.sprites.get(other.spriteIndex) : nullptr;
            if (body && body->visible) {
                visit(other, Point{ body->x, body->y });
            }
        }
    }

    bool canStand(Point from, Point to) const
    {
        return actorTactics::mayStep(actor, sprite, scene.map, to) && !scene.map.blocksMovement(from, to, sprite.collisionRadius * 1.1)
            && !scene.sprites.bodyBlocksPath(from, to, sprite.collisionRadius, &sprite);
    }

    double leash() const
    {
        return actor.patrolRadiusCells > 0.0
            ? (actor.patrolRadiusCells + kPursuitCells) * cell : std::numeric_limits<double>::infinity();
    }

    void perceive()
    {
        const auto away = distance(position(), player);
        const auto detection = actor.detectionRadiusCells * cell;
        auto reach = detection;
        if (mind.engaged) {
            // An alerted enemy looks farther.
            reach = (std::max)({ detection * 1.6, detection + actor.engagementHysteresisCells * cell,
                actor.attackRangeCells * cell });
        }
        else if (std::abs(turn(sprite.facingRadians, angleOf(position(), player))) > kPi * 0.55) {
            reach *= 0.55; // Behind the back only the steps give the player away.
        }
        else {
            reach *= 1.35;
        }
        const auto territory = actor.patrolRadiusCells > 0.0 ? (actor.patrolRadiusCells + kTerritoryMarginCells) * cell : 0.0;
        mind.seesPlayer = away > 0.0 && (reach <= 0.0 || away <= reach)
            && (mind.engaged || territory <= 0.0 || distance(home, player) <= territory)
            && !scene.map.blocksAttack(position(), player);

        if (mind.seesPlayer) {
            mind.lastSeen = player;
            mind.secondsSinceSeen = 0.0;
            mind.searchSeconds = 0.0;
            if (!mind.engaged) {
                // Something close is noticed sooner.
                const auto pace = reach > 0.0 ? 0.6 + away / reach : 1.0;
                mind.awareness += mind.reactionSeconds > 0.0 ? delta / (mind.reactionSeconds * pace) : 1.0;
                if (mind.awareness >= 1.0) {
                    engage();
                }
            }
        }
        else {
            mind.secondsSinceSeen += delta;
            if (!mind.engaged) {
                mind.awareness = (std::max)(0.0, mind.awareness - delta * 0.4);
            }
        }

        mind.laneClear = true;
        eachCompanion([&](SpriteActor&, Point at) {
            if (distanceToSegment(at, position(), player) < cell * 0.26 && distance(position(), at) < away) {
                mind.laneClear = false;
            }
        });
    }

    void engage()
    {
        actorTactics::alert(actor, player);
        // The shout reaches the companions, who need a moment to react.
        eachCompanion([&](SpriteActor& other, Point at) {
            if (!other.mind.engaged && distance(position(), at) < kWarningCells * cell
                && scene.map.actorSoundGain(position(), at, WorldMap::ActorSound::Shot) > 0.0) {
                actorTactics::alert(other, player);
                other.mind.pauseSeconds = 0.25 + 0.6 * randomUnit(other.mind);
            }
        });
    }

    void giveUp()
    {
        mind.engaged = false;
        mind.awareness = 0.0;
        mind.returning = true;
        mind.hasGoal = false;
        mind.takingCover = false;
        mind.route.clear();
        mind.routeSeconds = 0.0;
        actor.noiseAlertSecondsRemaining = 0.0;
        actor.attackBurstShotsRemaining = 0;
    }

    // Rates the reachable positions around the actor and picks the best one.
    void chooseShootingPosition()
    {
        const auto range = (std::max)(1.0, actor.attackRangeCells > 0.0 ? actor.attackRangeCells : actor.detectionRadiusCells);
        const auto nearest = (std::max)(actor.stoppingDistanceCells * 1.25, range * 0.2);
        const auto farthest = (std::max)(nearest + 0.5, range * 0.42);
        const bool wantsCover = mind.hurtSeconds > 0.0 && healthShare() < 0.5 && !mind.takingCover;

        const auto rate = [&](Point at) {
            const auto away = distance(at, player) / cell;
            double score = -2.0 * (std::max)({ 0.0, nearest - away, away - farthest });
            const bool exposed = !scene.map.blocksAttack(at, player);
            score += exposed == wantsCover ? -3.0 : 0.0;
            score -= 0.25 * distance(position(), at) / cell;
            if (distance(home, at) > leash()) {
                score -= 6.0;
            }
            eachCompanion([&](SpriteActor&, Point other) {
                score -= 1.6 * (std::max)(0.0, 1.1 - distance(at, other) / cell);
                if (exposed && distanceToSegment(other, at, player) < cell * 0.3) {
                    score -= 2.0; // A companion would take the shot.
                }
                // Surround the player instead of queueing on the same side.
                score -= 0.8 * (std::max)(0.0, 0.7 - std::abs(turn(angleOf(player, at), angleOf(player, other))));
            });
            return score + 0.7 * randomUnit(mind);
        };

        auto best = position();
        auto bestScore = rate(best) - 0.35; // A standing target is easy to hit.
        const auto start = randomUnit(mind) * kPi;
        for (int ring = 0; ring < 2; ++ring) {
            for (int i = 0; i < 10; ++i) {
                const auto angle = start + (i + 0.5 * ring) * kPi / 5.0;
                const auto reach = cell * (ring ? 1.5 : 0.75);
                const Point at{ sprite.x + std::cos(angle) * reach, sprite.y + std::sin(angle) * reach };
                if (!canStand(position(), at)) {
                    continue;
                }
                if (const auto score = rate(at); score > bestScore) {
                    bestScore = score;
                    best = at;
                }
            }
        }
        mind.goal = best;
        mind.takingCover = wantsCover && scene.map.blocksAttack(best, player);
        mind.decisionSeconds = mind.takingCover ? 1.6 + randomUnit(mind) : 0.7 + 0.9 * randomUnit(mind);
    }

    // Companions share out the sides of the player, so that they do not arrive in a line.
    void chooseChargeGoal()
    {
        mind.goal = player;
        mind.decisionSeconds = 0.35 + 0.3 * randomUnit(mind);
        const auto away = distance(position(), player);
        if (away < cell * 1.4) {
            return;
        }
        double pressure = 0.0;
        const auto bearing = angleOf(player, position());
        eachCompanion([&](SpriteActor& other, Point at) {
            const auto gap = turn(angleOf(player, at), bearing);
            if (other.mind.engaged && distance(at, player) < away && std::abs(gap) < 0.9) {
                pressure += gap < 0.0 ? -1.0 : 1.0;
            }
        });
        if (pressure == 0.0) {
            return;
        }
        const auto side = bearing + std::copysign(1.1, pressure);
        const Point flank{ player.first + std::cos(side) * cell, player.second + std::sin(side) * cell };
        if (canStand(position(), flank)) {
            mind.goal = flank;
        }
    }

    // A straight way without a ledge and inside the area.
    bool staysOnFloor(Point from, Point to) const
    {
        if (!scene.map.hasRampTerrain() && !actor.area) {
            return true;
        }
        const auto steps = static_cast<int>(std::ceil(distance(from, to) / (cell * 0.08)));
        auto height = scene.map.floorHeightAt(from.first, from.second);
        for (int i = 1; i <= steps; ++i) {
            const auto share = static_cast<double>(i) / steps;
            const Point at{ std::lerp(from.first, to.first, share), std::lerp(from.second, to.second, share) };
            const auto floor = scene.map.floorHeightAt(at.first, at.second); // No step may jump over an edge.
            if (floor < height - kLedge * cell || !onFloor(actor, sprite, scene.map, at)) {
                return false;
            }
            height = floor;
        }
        return true;
    }

    // Next point on the way to a target, around the obstacles.
    Point nextStep(Point target)
    {
        const auto radius = (std::max)(1.0, sprite.collisionRadius);
        if (!scene.map.blocksMovement(position(), target, radius) && staysOnFloor(position(), target)) {
            mind.route.clear();
            return target;
        }
        mind.routeSeconds -= delta;
        const bool moved = !mind.route.empty() && distance(mind.route.back(), target) > cell;
        if ((mind.route.empty() || moved) && mind.routeSeconds <= 0.0 && routeBudget) {
            routeBudget = false;
            mind.route = guideRoute(scene.map, position(), target, radius, nullptr, WorldMap::DoorPolicy::Current,
                [this](Point from, Point to) { return staysOnFloor(from, to); });
            mind.routeSeconds = mind.route.empty() ? 2.5 : 0.8;
        }
        while (!mind.route.empty() && distance(position(), mind.route.front()) < cell * 0.12) {
            mind.route.erase(mind.route.begin());
        }
        return mind.route.empty() ? target : mind.route.front();
    }

    // Returns whether the actor moved.
    bool walk(Point target, double speedFactor, bool direct)
    {
        const auto away = distance(position(), target);
        const auto step = direct || away < cell * 0.05 ? target : nextStep(target);
        const auto gap = distance(position(), step);
        const auto top = actor.speedCellsPerSecond * cell * speedFactor;
        Point wanted{};
        if (gap > cell * 0.03) {
            // Slow down before the end of the way, not at every corner.
            const auto speed = (std::min)(top, step == target ? gap * 4.0 : top);
            wanted = { (step.first - sprite.x) / gap * speed, (step.second - sprite.y) / gap * speed };
        }
        const auto blend = 1.0 - std::exp(-8.0 * delta);
        mind.velocity.first += (wanted.first - mind.velocity.first) * blend;
        mind.velocity.second += (wanted.second - mind.velocity.second) * blend;
        const auto speed = std::hypot(mind.velocity.first, mind.velocity.second);
        if (speed < actor.speedCellsPerSecond * cell * 0.06) {
            return false;
        }

        const auto heading = std::atan2(mind.velocity.second, mind.velocity.first);
        for (const auto offset : { 0.0, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5 }) {
            const auto angle = heading + offset * mind.steerSign;
            const auto length = speed * delta * (std::abs(offset) > 0.9 ? 0.7 : 1.0);
            const Point next{ sprite.x + std::cos(angle) * length, sprite.y + std::sin(angle) * length };
            if (actorTactics::mayStep(actor, sprite, scene.map, next)
                && scene.sprites.move(actor.spriteIndex, next.first - sprite.x, next.second - sprite.y, scene.map)) {
                if (offset < 0.0) {
                    mind.steerSign = -mind.steerSign;
                }
                if (offset != 0.0) {
                    mind.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
                }
                return true;
            }
        }
        mind.velocity = {};
        mind.decisionSeconds = 0.0;
        mind.routeSeconds = (std::min)(mind.routeSeconds, 0.3);
        return false;
    }

    void animate(bool moved)
    {
        const bool shooting = actor.rangedAttack
            && (actor.attackBurstShotsRemaining > 0 || actor.attackHoldSecondsRemaining > 0.0);
        if (shooting) {
            actor.state = ActorState::Attacking;
            sprite.setAnimationOrFallback("attack", "idle");
        }
        else {
            sprite.setAnimationOrFallback(moved ? "walk" : "idle", "idle");
        }
        sprite.advanceAnimation(delta);
    }

    void fight()
    {
        actor.state = ActorState::Chasing;
        const auto away = distance(position(), player);
        const auto bearing = angleOf(position(), player);
        const auto hurry = healthShare() < 0.4 ? 1.2 : 1.0;
        face(sprite, bearing);
        sprite.lookRadians = bearing;

        if (!actor.rangedAttack) {
            if (away <= actor.stoppingDistanceCells * cell) {
                mind.velocity = {};
                sprite.setAnimationOrFallback(sprite.timedMeleeClip() ? "idle" : "attack", "idle");
                sprite.advanceAnimation(delta);
                return;
            }
            if (mind.decisionSeconds <= 0.0) {
                chooseChargeGoal();
            }
            const bool charging = away < cell * 3.0;
            animate(walk(charging && mind.goal == player ? player : mind.goal, (charging ? 1.45 : 1.1) * hurry, false));
            return;
        }

        if (!mind.hasGoal || mind.decisionSeconds <= 0.0) {
            chooseShootingPosition();
            mind.hasGoal = true;
        }
        const auto toGoal = angleOf(position(), mind.goal);
        const bool shooting = actor.attackBurstShotsRemaining > 0 || actor.attackHoldSecondsRemaining > 0.0;
        // Shooting on the move needs a body whose torso turns apart from the legs.
        const bool layered = sprite.model && (sprite.model->hover || (sprite.model->rig && sprite.model->rig->torso));
        const auto pace = shooting ? (layered ? 0.45 : 0.0)
            : mind.takingCover ? 1.3
            : std::abs(turn(bearing, toGoal)) > 1.9 ? 0.75 : 0.95;
        animate(walk(mind.goal, pace * hurry, true));
    }

    void search()
    {
        actor.state = ActorState::Chasing;
        actor.attackBurstShotsRemaining = 0;
        mind.hasGoal = false;
        if (mind.takingCover && mind.decisionSeconds > 0.0) {
            // Wait behind the obstacle for the player to come.
            const auto bearing = angleOf(position(), mind.lastSeen);
            face(sprite, bearing);
            sprite.lookRadians = bearing;
            animate(walk(mind.goal, 1.2, true));
            return;
        }
        mind.takingCover = false;
        const bool arrived = distance(position(), mind.lastSeen) < cell * 0.45;
        const bool moved = !arrived && walk(mind.lastSeen, 1.1, false);
        if (moved) {
            face(sprite, std::atan2(mind.velocity.second, mind.velocity.first));
            sprite.lookRadians.reset();
        }
        else {
            // Look left and right, turning a little each time.
            mind.velocity = {};
            mind.searchSeconds += delta;
            const auto sweep = std::sin(mind.searchSeconds * 2.2);
            sprite.lookRadians = sprite.facingRadians + sweep * 0.9;
            face(sprite, std::remainder(sprite.facingRadians + mind.steerSign * 0.7 * delta, 2.0 * kPi));
        }
        animate(moved);
        if (mind.searchSeconds > kSearchSeconds || mind.secondsSinceSeen > kForgetSeconds) {
            giveUp();
        }
    }

    bool goHome()
    {
        const auto away = distance(position(), home);
        const auto close = (std::max)(cell * 0.12, actor.patrolCircuit ? actor.patrolRadiusCells * cell * 0.5 : 0.0);
        actor.state = ActorState::Returning;
        const bool moved = away > close && walk(home, 0.9, false);
        if (moved) {
            face(sprite, std::atan2(mind.velocity.second, mind.velocity.first));
            animate(true);
            mind.searchSeconds = 0.0;
            return true;
        }
        mind.searchSeconds += delta;
        if (away > close && mind.searchSeconds < 2.0) {
            animate(false);
            return true;
        }
        mind.returning = false;
        mind.velocity = {};
        if (!actor.patrolCircuit && away <= close) {
            face(sprite, mind.homeFacing);
        }
        return false;
    }

    bool think()
    {
        mind.pauseSeconds = (std::max)(0.0, mind.pauseSeconds - delta);
        mind.hurtSeconds = (std::max)(0.0, mind.hurtSeconds - delta);
        mind.decisionSeconds = (std::max)(0.0, mind.decisionSeconds - delta);
        sprite.lookRadians.reset();
        perceive();

        if (mind.engaged && distance(position(), home) > leash() + cell * 0.5) {
            giveUp();
        }
        if (mind.engaged) {
            if (mind.pauseSeconds > 0.0) {
                const auto bearing = angleOf(position(), mind.lastSeen);
                actor.state = ActorState::Chasing;
                face(sprite, bearing);
                sprite.lookRadians = bearing;
                animate(false);
            }
            else if (mind.seesPlayer) {
                fight();
            }
            else {
                search();
            }
            return true;
        }
        if (mind.returning) {
            return goHome();
        }
        if (mind.awareness > 0.25) {
            // Something moved over there.
            sprite.lookRadians = angleOf(position(), mind.lastSeen);
        }
        return false;
    }
};

} // namespace

bool actorTactics::mayStep(const SpriteActor& actor, const Sprite& sprite, const WorldMap& map, ActorMind::Point to) noexcept
{
    if ((!map.hasRampTerrain() && !actor.area) || onFloor(actor, sprite, map, to)) {
        return true;
    }
    return !onFloor(actor, sprite, map, { sprite.x, sprite.y })
        && map.floorHeightAt(to.first, to.second) > map.floorHeightAt(sprite.x, sprite.y) - 0.125 * cellSizeOf(map);
}

void actorTactics::alert(SpriteActor& actor, ActorMind::Point source)
{
    auto& mind = actor.mind;
    if (!mind.enabled) {
        return;
    }
    if (!mind.engaged) {
        mind.velocity = {};
        mind.hasGoal = false;
        mind.route.clear();
        mind.routeSeconds = 0.0;
    }
    mind.engaged = true;
    mind.returning = false;
    mind.awareness = 1.0;
    mind.lastSeen = source;
    mind.secondsSinceSeen = 0.0;
    mind.searchSeconds = 0.0;
}

bool actorTactics::update(const ActorScene& scene, std::vector<SpriteActor>& actors, std::size_t index,
    double deltaSeconds, bool& routeBudget)
{
    auto& actor = actors[index];
    auto* sprite = scene.sprites.get(actor.spriteIndex);
    return sprite && Thinker{ scene, actors, actor, actor.mind, *sprite, deltaSeconds, routeBudget }.think();
}

bool actorTactics::mayShoot(const std::vector<SpriteActor>& actors, const SpriteActor& actor) noexcept
{
    if (!actor.mind.enabled) {
        return true;
    }
    if (!actor.mind.engaged || actor.mind.pauseSeconds > 0.0 || !actor.mind.laneClear) {
        return false;
    }
    // A burst in progress goes on. New ones wait until fewer companions are shooting.
    return actor.attackBurstShotsRemaining > 0
        || std::count_if(actors.begin(), actors.end(), [&](const SpriteActor& other) {
            return &other != &actor && other.rangedAttack && alive(other) && other.attackBurstShotsRemaining > 0;
        }) < kShootersAtOnce;
}
