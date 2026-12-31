// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "BodyFall.h"

#include "Sprite.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

using Point = WorldMap::Point2d;

constexpr double kDelaySeconds = 0.2; // The body starts to sink before it goes.
constexpr double kSlideSeconds = 0.5;
constexpr double kLiftCells = 0.42;
constexpr double kGravityCells = 6.0; // Per second, per second.
constexpr double kDropCells = 0.25;
constexpr double kOverhang = 0.04; // The share of the body that may stick out.

// Where the dead body reaches on the floor, from the point where the sprite stands.
std::vector<Point> lyingShape(const Sprite& sprite)
{
    if (!sprite.model || !sprite.model->rig || !sprite.model->mesh || !sprite.model->rig->clips.contains("death")) {
        return {};
    }
    const auto& model = *sprite.model;
    const auto& rig = *model.rig;
    const auto& vertices = model.mesh->vertices;
    if (rig.influences.size() != vertices.size()) {
        return {};
    }
    const auto pose = rig.pose("death", rig.clip("death").seconds);
    const auto size = sprite.scale * sprite.growth * model.scale;
    const auto yaw = sprite.modelFacingRadians.value_or(sprite.facingRadians) + model.yawDegrees * std::numbers::pi / 180.0;
    const auto c = std::cos(yaw) * size, s = std::sin(yaw) * size;
    std::vector<Point> shape;
    const auto stride = (std::max)(std::size_t{ 1 }, vertices.size() / 160);
    for (std::size_t i = 0; i < vertices.size(); i += stride) {
        const auto& bone = pose[static_cast<std::size_t>(rig.influences[i].bones[0])];
        if (bone == SpriteModelRig::Bone{}) {
            continue;
        }
        const auto at = SpriteModelRig::transform(bone, vertices[i].position);
        shape.emplace_back(c * at[0] - s * at[2], s * at[0] + c * at[2]);
    }
    return shape;
}

Point plus(Point a, Point b) noexcept { return { a.first + b.first, a.second + b.second }; }

} // namespace

std::optional<BodyFall> BodyFall::plan(const WorldMap& map, const Sprite& sprite)
{
    if (!map.hasRampTerrain()) {
        return std::nullopt;
    }
    const auto shape = lyingShape(sprite);
    if (shape.empty()) {
        return std::nullopt;
    }
    const auto cell = static_cast<double>(map.getCellDx());
    const Point center{ sprite.x, sprite.y };
    const auto ground = map.floorHeightAt(center.first, center.second);
    const auto inside = [&](Point p) {
        return p.first > 0.0 && p.second > 0.0 && p.first < map.getMaxX() && p.second < map.getMaxY();
    };
    // The share of the body that a wall or an edge would cut off here.
    const auto cut = [&](Point at) {
        const auto floor = map.floorHeightAt(at.first, at.second);
        std::size_t count = 0;
        for (const auto& reach : shape) {
            const auto p = plus(at, reach);
            count += !inside(p) || std::abs(map.floorHeightAt(p.first, p.second) - floor) > kDropCells * cell
                || map.structureBlocksShot(at, p, floor + 0.12 * cell, floor + 0.12 * cell);
        }
        return static_cast<double>(count) / static_cast<double>(shape.size());
    };
    if (cut(center) <= kOverhang) {
        return std::nullopt;
    }

    Point over{};
    int hanging = 0;
    for (const auto& reach : shape) {
        const auto p = plus(center, reach);
        if (inside(p) && map.floorHeightAt(p.first, p.second) < ground - kDropCells * cell) {
            over = plus(over, reach);
            ++hanging;
        }
    }
    BodyFall fall;
    fall.from = fall.to = center;
    fall.fromHeight = ground;
    if (hanging > kOverhang * shape.size() && std::hypot(over.first, over.second) > 0.0) {
        const auto heading = std::atan2(over.second, over.first);
        for (double away = 0.3; away < 3.0; away += 0.1) {
            for (const double turn : { 0.0, 0.35, -0.35, 0.7, -0.7 }) {
                const Point at = plus(center, { away * cell * std::cos(heading + turn), away * cell * std::sin(heading + turn) });
                if (!inside(at) || map.floorHeightAt(at.first, at.second) > ground - kDropCells * cell || cut(at) > 0.0) {
                    continue;
                }
                fall.to = at;
                fall.toHeight = map.floorHeightAt(at.first, at.second);
                fall.gravity = kGravityCells * cell;
                fall.lift = std::sqrt(2.0 * fall.gravity * kLiftCells * cell);
                fall.duration = (fall.lift + std::sqrt(fall.lift * fall.lift
                    + 2.0 * fall.gravity * (fall.fromHeight - fall.toHeight))) / fall.gravity;
                return fall;
            }
        }
    }
    // The nearest place on the same floor where it lies free.
    for (double away = 0.05; away < 1.0; away += 0.05) {
        for (int i = 0; i < 16; ++i) {
            const auto angle = i * std::numbers::pi / 8.0;
            const Point at = plus(center, { away * cell * std::cos(angle), away * cell * std::sin(angle) });
            if (!inside(at) || std::abs(map.floorHeightAt(at.first, at.second) - ground) > kDropCells * cell
                || map.structureBlocksShot(center, at, ground + 0.12 * cell, ground + 0.12 * cell) || cut(at) > kOverhang) {
                continue;
            }
            fall.to = at;
            fall.toHeight = map.floorHeightAt(at.first, at.second);
            fall.duration = kSlideSeconds;
            return fall;
        }
    }
    return std::nullopt;
}

bool BodyFall::advance(const WorldMap& map, Sprite& sprite, double deltaSeconds)
{
    seconds += deltaSeconds;
    const auto time = std::clamp(seconds - kDelaySeconds, 0.0, duration);
    const bool landed = time >= duration;
    const auto share = duration > 0.0 ? time / duration : 1.0;
    sprite.x = std::lerp(from.first, to.first, share);
    sprite.y = std::lerp(from.second, to.second, share);
    const auto height = gravity > 0.0 ? fromHeight + time * (lift - 0.5 * gravity * time) : std::lerp(fromHeight, toHeight, share);
    sprite.verticalOffset = landed ? 0.0 : height - map.groundHeightAt(sprite.x, sprite.y);
    return !landed;
}
