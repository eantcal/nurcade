// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Companion.h"

#include "Lifts.h"
#include "Mission.h"
#include "Player.h"
#include "Sprite.h"
#include "SpriteCollection.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace {

constexpr const char* kCaptiveName = "mission_captive";
constexpr const char* kCompanionName = "mission_companion";

// In cells and seconds.
constexpr double kRescueReach = 1.0;
constexpr double kFollowDistance = 0.85;
constexpr double kPersonalSpace = 0.42;
constexpr double kStrollSpeed = 1.6;
constexpr double kFastestSpeed = 7.0;
constexpr double kTrailStep = 0.2;
constexpr double kSeatOffset = 0.3;
constexpr double kCornerOffset = 0.27;
constexpr double kThanksSeconds = 7.0; // The guide waits before the next instruction.
constexpr double kPatience = 2.5; // Then they catch up, out of sight.

double distance(WorldMap::Point2d a, WorldMap::Point2d b)
{
    return std::hypot(a.first - b.first, a.second - b.second);
}

} // namespace

Companion::Companion(std::function<void(const std::string&)> say)
    : m_say(std::move(say))
{
}

bool Companion::isCompanion(const SceneLoader::SpriteInstance& instance) noexcept
{
    return instance.name == kCaptiveName || instance.name == kCompanionName;
}

void Companion::enterLevel(SpriteCollection& sprites, std::size_t spriteIndex)
{
    m_index = spriteIndex;
    m_placed = m_boarding = false;
    m_talkSeconds = 0.0;
    if (auto* body = sprites.get(spriteIndex)) {
        m_home = { body->x, body->y };
        m_homeFacing = body->facingRadians;
        body->visible = false; // update() shows it.
        body->followsGround = true;
        body->solidBody = false; // Never in the way of the player.
    }
}

std::optional<WorldMap::Point2d> Companion::position(const SpriteCollection& sprites) const
{
    const auto* body = m_free && m_placed ? sprites.get(m_index) : nullptr;
    return body && body->visible ? std::optional(Point{ body->x, body->y }) : std::nullopt;
}

std::optional<WorldMap::Point2d> Companion::cabin(const GuideScene& scene) const
{
    const auto width = static_cast<double>(scene.map.getCellDx());
    const auto height = static_cast<double>(scene.map.getCellDy());
    const auto row = scene.player.getRow(scene.map.getCellDy());
    const auto column = scene.player.getCol(scene.map.getCellDx());
    return scene.lifts.startsAt(scene.layer, scene.map, row, column)
        ? std::optional(Point{ (column + 0.5) * width, (row + 0.5) * height }) : std::nullopt;
}

// The free place with the most room for everybody: beside the player or in a corner.
std::optional<WorldMap::Point2d> Companion::seat(const GuideScene& scene, const Sprite& body, Point center) const
{
    const auto cell = static_cast<double>(scene.map.getCellDx());
    const auto player = scene.player.getPosition();
    const auto door = [&](int x, int y) {
        return !scene.map.blocksMovement(center, { center.first + x * cell, center.second + y * cell },
            body.collisionRadius, WorldMap::DoorPolicy::PlanRoute);
    };
    const bool doorAlongX = door(1, 0) || door(-1, 0);
    const bool doorAlongY = door(0, 1) || door(0, -1);
    std::optional<Point> best;
    double most = 0.0;
    for (const auto& side : { std::pair{ -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } }) {
        const bool isCorner = side.first && side.second;
        // Nobody stands in front of the door.
        if (!isCorner && (side.first ? doorAlongX : doorAlongY)) {
            continue;
        }
        const auto offset = (isCorner ? kCornerOffset : kSeatOffset) * cell;
        const Point corner{ center.first + side.first * offset, center.second + side.second * offset };
        // The guide also stands in a corner.
        if (scene.map.blocksMovement(corner, corner, body.collisionRadius)
            || scene.sprites.bodyBlocksPath(corner, corner, body.collisionRadius, &body, false)) {
            continue;
        }
        const auto room = distance(corner, player) - 0.02 * distance(corner, { body.x, body.y });
        if (!best || room > most) {
            best = corner;
            most = room;
        }
    }
    return best;
}

bool Companion::place(const GuideScene& scene, Sprite& body) const
{
    const auto player = scene.player.getPosition();
    const auto put = [&](Point p) {
        body.x = p.first;
        body.y = p.second;
        return true;
    };
    if (const auto center = cabin(scene)) {
        if (const auto corner = seat(scene, body, *center)) {
            return put(*corner);
        }
    }
    const auto behind = std::numbers::pi
        + 2.0 * std::numbers::pi * ((scene.player.getAlpha() + scene.player.degHalfVisual()) % scene.player.deg360())
            / scene.player.deg360();
    for (const double radius : { 0.75, 0.5, 1.0, 0.3 }) {
        for (int i = 0; i < 16; ++i) {
            // Behind the player first, then alternately along both sides.
            const auto angle = behind + (i % 2 ? 1 : -1) * ((i + 1) / 2) * std::numbers::pi / 8;
            const Point p{ player.first + radius * scene.map.getCellDx() * std::cos(angle),
                player.second + radius * scene.map.getCellDx() * std::sin(angle) };
            if (!scene.map.blocksMovement(player, p, body.collisionRadius)
                && !scene.sprites.bodyBlocksPath(p, p, body.collisionRadius, &body, false)) {
                return put(p);
            }
        }
    }
    return false;
}

void Companion::update(const GuideScene& scene, SpriteLedger& ledger, double seconds)
{
    auto* body = scene.sprites.get(m_index);
    const auto& captive = scene.mission.captive();
    if (!body || !captive) {
        return;
    }
    if (!m_placed) {
        m_free = ledger.captiveFreed;
        m_trail.clear();
        m_speed = m_stuckSeconds = 0.0;
        m_boarding = m_walking = false;
        if (m_free) {
            body->visible = m_placed = place(scene, *body);
        }
        else {
            body->visible = scene.layer == captive->layerId;
            body->x = m_home.first;
            body->y = m_home.second;
            body->facingRadians = m_homeFacing;
            m_placed = true;
        }
        body->setAnimationOrFallback("idle", "idle");
        if (!m_placed) {
            return;
        }
    }

    m_talkSeconds = std::max(0.0, m_talkSeconds - seconds);
    const auto player = scene.player.getPosition();
    if (!m_free) {
        const Point here{ body->x, body->y };
        if (scene.layer != captive->layerId || distance(here, player) > kRescueReach * scene.map.getCellDx()
            || scene.map.blocksMovement(here, player, body->collisionRadius)) {
            return;
        }
        m_free = ledger.captiveFreed = true;
        m_talkSeconds = kThanksSeconds;
        m_say(scene.mission.plan().captiveThanks);
    }
    follow(scene, *body, seconds);
}

void Companion::follow(const GuideScene& scene, Sprite& body, double seconds)
{
    const auto cell = static_cast<double>(scene.map.getCellDx());
    const auto player = scene.player.getPosition();
    const Point here{ body.x, body.y };
    const auto free = [&](Point from, Point to) { return !scene.map.blocksMovement(from, to, body.collisionRadius); };

    if (m_trail.empty() || distance(m_trail.back(), player) > kTrailStep * cell) {
        m_trail.push_back(player);
    }

    const auto center = cabin(scene);
    const auto corner = center ? seat(scene, body, *center) : std::nullopt;
    const auto inside = center && std::abs(here.first - center->first) < 0.36 * cell
        && std::abs(here.second - center->second) < 0.36 * cell;
    m_boarding = center && !inside;

    // Enter through the middle of the door, on the side of the seat.
    std::optional<Point> doorway;
    if (const auto away = center ? distance(here, *center) : 0.0; corner && away > 0.36 * cell) {
        doorway = Point{ center->first + (here.first - center->first) * 0.15 * cell / away + (corner->first - center->first) * 0.3,
            center->second + (here.second - center->second) * 0.15 * cell / away + (corner->second - center->second) * 0.3 };
    }

    // Go straight for the player or the seat when nothing is in between, otherwise the way that the player took.
    const auto goal = corner.value_or(player);
    const auto apart = distance(here, player);
    const bool near = corner ? distance(here, *corner) < 0.04 * cell : apart < kFollowDistance * cell && free(here, player);
    std::optional<Point> next;
    if (near) {
        m_trail.assign(1, player);
    }
    else if (free(here, goal)) {
        next = goal;
    }
    else if (doorway && free(here, *doorway)) {
        next = doorway;
    }
    else {
        for (auto i = m_trail.size(); i-- > 0;) {
            if (free(here, m_trail[i])) {
                next = m_trail[i];
                m_trail.erase(m_trail.begin(), m_trail.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }

    // Make room for a player who comes back.
    if (!center && apart < kPersonalSpace * cell) {
        const auto away = apart > 1e-6 ? std::atan2(here.second - player.second, here.first - player.first) : 0.0;
        for (const double turn : { 0.0, 0.7, -0.7, 1.4, -1.4 }) {
            const Point to{ here.first + 0.3 * cell * std::cos(away + turn), here.second + 0.3 * cell * std::sin(away + turn) };
            if (free(here, to)) {
                next = to;
                break;
            }
        }
    }

    const auto reach = next ? distance(here, *next) : 0.0;
    const auto lag = apart - kFollowDistance * cell;
    const auto wanted = reach < 0.02 * cell ? 0.0
        : center || lag <= 0.0 ? kStrollSpeed * cell : std::clamp(3.0 * lag, kStrollSpeed * cell, kFastestSpeed * cell);
    m_speed += (wanted - m_speed) * std::min(1.0, 8.0 * seconds);
    bool moved = false;
    if (next && reach > 0.0 && wanted > 0.0) {
        const auto step = std::min(1.0, m_speed * seconds / reach);
        const Point to{ here.first + step * (next->first - here.first), here.second + step * (next->second - here.second) };
        if (free(here, to)) {
            body.x = to.first;
            body.y = to.second;
            moved = true;
        }
    }

    // A door may have closed, or the player has jumped. Nobody sees the shortcut.
    const bool lost = !near && !moved && !center;
    m_stuckSeconds = lost ? m_stuckSeconds + seconds : 0.0;
    if (m_stuckSeconds > kPatience) {
        m_stuckSeconds = 0.0;
        if (scene.map.blocksLineOfSight(player, here) && place(scene, body)) {
            m_trail.assign(1, player);
        }
    }

    m_walking = moved && m_speed > (m_walking ? 0.2 : 0.5) * cell;
    body.setAnimationOrFallback(m_walking ? "walk" : "idle", "idle");
    const auto facing = m_walking ? std::atan2(next->second - here.second, next->first - here.first)
        : std::atan2(player.second - body.y, player.first - body.x);
    const auto turn = std::remainder(facing - body.facingRadians, 2 * std::numbers::pi);
    body.facingRadians += std::clamp(turn, -7.0 * seconds, 7.0 * seconds);
}
