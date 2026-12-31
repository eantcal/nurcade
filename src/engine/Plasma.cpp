// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Plasma.h"

#include "Player.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

using Point = Plasma::Point;

constexpr double kViewScale = 500'000.0; // The wall projection scale of both players.
constexpr double kProbe = 3.0; // World units to either side of a surface.

Point along(const Point& from, const Point& direction, double distance) noexcept
{
    return { from[0] + direction[0] * distance, from[1] + direction[1] * distance, from[2] + direction[2] * distance };
}

Point between(const Point& from, const Point& to) noexcept
{
    return { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
}

double dot(const Point& a, const Point& b) noexcept
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Point cross(const Point& a, const Point& b) noexcept
{
    return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
}

Point unit(const Point& vector) noexcept
{
    const auto length = std::sqrt(dot(vector, vector));
    return length > 0.0 ? Point{ vector[0] / length, vector[1] / length, vector[2] / length } : Point{};
}

WorldMap::Point2d flat(const Point& point) noexcept
{
    return { point[0], point[2] };
}

bool insideLevel(const WorldMap& map, const Point& point) noexcept
{
    return point[0] >= 0.0 && point[2] >= 0.0 && point[0] < map.getMaxX() && point[2] < map.getMaxY();
}

std::pair<int, int> cellOf(const WorldMap& map, const Point& point) noexcept
{
    return { static_cast<int>(point[2] / map.getCellDy()), static_cast<int>(point[0] / map.getCellDx()) };
}

// Walls that let the light through take no burn, nor does the empty part above a low wall.
bool wallCovers(const WorldMap& map, const Point& inside) noexcept
{
    const auto [row, column] = cellOf(map, inside);
    const auto* block = insideLevel(map, inside) ? map.blockAtCell(row, column) : nullptr;
    if (!block || block->walls.empty() || block->door.enabled) {
        return true;
    }
    return std::any_of(block->walls.begin(), block->walls.end(), [&](const nu::rcade::WallSpan& wall) {
        return wall.kind == nu::rcade::WallSpanKind::Solid && inside[1] >= wall.bottom && inside[1] <= wall.top;
    });
}

struct ModelHit {
    double share;
    Point normal;
};

// A model in the level, seen from its own axes. The leaf of a door is where it has turned to.
struct PlacedMesh {
    const WorldModel& model;
    double base;
    double cs;
    double sn;

    PlacedMesh(const WorldMap& map, const WorldModel& placed) noexcept
        : model(placed)
        , base(map.modelBaseHeight(placed))
    {
        const auto angle = std::remainder(placed.yawDegrees + map.leafAngle(placed), 360.0) * std::numbers::pi / 180.0;
        cs = std::cos(angle);
        sn = std::sin(angle);
    }

    Point local(const Point& world) const noexcept
    {
        const auto dx = (world[0] - model.x) / model.height;
        const auto dz = (world[2] - model.y) / model.height;
        return { dx * cs + dz * sn, (world[1] - base) / model.height, dz * cs - dx * sn };
    }

    std::optional<ModelHit> hit(const Point& from, const Point& to) const
    {
        const auto origin = local(from);
        const auto step = between(origin, local(to));
        const auto& mesh = *model.mesh;
        std::optional<ModelHit> nearest;
        const auto corner = [&mesh](std::uint32_t index) {
            const auto& position = mesh.vertices[index].position;
            return Point{ position[0], position[1], position[2] };
        };
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const auto a = corner(mesh.indices[i]);
            const auto ab = between(a, corner(mesh.indices[i + 1]));
            const auto ac = between(a, corner(mesh.indices[i + 2]));
            const auto p = cross(step, ac);
            const auto determinant = dot(ab, p);
            if (std::abs(determinant) < 1e-14) {
                continue;
            }
            const auto s = between(a, origin);
            const auto u = dot(s, p) / determinant;
            const auto q = cross(s, ab);
            const auto v = dot(step, q) / determinant;
            const auto share = dot(ac, q) / determinant;
            if (u < 0.0 || v < 0.0 || u + v > 1.0 || share < 0.0 || share > (nearest ? nearest->share : 1.0)) {
                continue;
            }
            auto normal = unit(cross(ab, ac));
            if (dot(normal, step) > 0.0) {
                normal = { -normal[0], -normal[1], -normal[2] };
            }
            nearest = ModelHit{ share, { normal[0] * cs - normal[2] * sn, normal[1], normal[0] * sn + normal[2] * cs } };
        }
        return nearest;
    }
};

bool hasLeaf(const WorldMap& map, int row, int column) noexcept
{
    return std::any_of(map.getModels().begin(), map.getModels().end(), [&](const WorldModel& model) {
        return model.swingDegrees != 0.0 && map.doorCellOf(model) == std::pair{ row, column };
    });
}

// Keeps a mark on the leaf of a door that turns.
void follow(const WorldMap& map, Plasma::Mark& mark) noexcept
{
    if (!mark.leaf || *mark.leaf >= map.getModels().size()) {
        return;
    }
    const auto& leaf = map.getModels()[*mark.leaf];
    const auto degrees = map.leafAngle(leaf);
    if (degrees == mark.leafDegrees) {
        return;
    }
    const auto angle = (degrees - mark.leafDegrees) * std::numbers::pi / 180.0;
    const auto cs = std::cos(angle), sn = std::sin(angle);
    const auto turn = [&](Point& vector) {
        vector = { vector[0] * cs - vector[2] * sn, vector[1], vector[0] * sn + vector[2] * cs };
    };
    const Point hinge{ leaf.x, 0.0, leaf.y };
    auto arm = between(hinge, mark.at);
    turn(arm);
    mark.at = along(hinge, arm, 1.0);
    turn(mark.normal);
    turn(mark.side);
    turn(mark.up);
    mark.leafDegrees = degrees;
}

double distanceToSegment(const WorldMap::Point2d& point, const Point& from, const Point& to) noexcept
{
    const auto dx = to[0] - from[0];
    const auto dy = to[2] - from[2];
    const auto length = dx * dx + dy * dy;
    const auto share = length > 0.0
        ? std::clamp(((point.first - from[0]) * dx + (point.second - from[2]) * dy) / length, 0.0, 1.0) : 0.0;
    return std::hypot(from[0] + dx * share - point.first, from[2] + dy * share - point.second);
}

// Points away from the wall around the last free point before it.
Point wallNormal(const WorldMap& map, const Point& free, const Point& step) noexcept
{
    constexpr int directions = 32;
    double x = 0.0, y = 0.0;
    for (int i = 0; i < directions; ++i) {
        const auto angle = 2.0 * std::numbers::pi * i / directions;
        const auto dx = std::cos(angle), dy = std::sin(angle);
        if (map.blocksLineOfSight(flat(free), { free[0] + dx * kProbe * 2.0, free[2] + dy * kProbe * 2.0 })) {
            x -= dx;
            y -= dy;
        }
    }
    const auto length = std::hypot(x, y);
    if (length < 0.5) {
        return unit({ -step[0], 0.0, -step[2] });
    }
    x /= length;
    y /= length;
    // Nearly every wall follows the grid.
    if (std::abs(x) > 0.97 || std::abs(y) > 0.97) {
        x = std::abs(x) > 0.97 ? std::copysign(1.0, x) : 0.0;
        y = x == 0.0 ? std::copysign(1.0, y) : 0.0;
    }
    return { x, 0.0, y };
}

template <typename Supported>
Plasma::Mark makeMark(const WorldMap& map, const Point& at, const Point& normal, double radiusCells, const Supported& supported)
{
    Plasma::Mark mark;
    mark.at = at;
    mark.normal = normal;
    mark.side = std::abs(normal[1]) > 0.9 ? Point{ 1.0, 0.0, 0.0 } : unit(cross({ 0.0, 1.0, 0.0 }, normal));
    mark.up = cross(normal, mark.side);
    mark.radius = radiusCells * map.getCellDx();
    constexpr int steps = 10;
    for (std::size_t edge = 0; edge < mark.reach.size(); ++edge) {
        const auto& axis = edge < 2 ? mark.side : mark.up;
        const auto sign = edge % 2 ? 1.0 : -1.0;
        for (int i = 1; i <= steps; ++i) {
            const auto distance = mark.radius * i / steps;
            if (!supported(along(at, axis, sign * distance))) {
                break;
            }
            mark.reach[edge] = distance;
        }
    }
    return mark;
}

} // namespace

double viewClimb(const Player& player, const WorldMap& map) noexcept
{
    return player.getSlope() * static_cast<double>(map.getCellDy()) / (2.0 * kViewScale);
}

double viewSlope(double climb, const WorldMap& map) noexcept
{
    return climb * 2.0 * kViewScale / map.getCellDy();
}

void Plasma::clear()
{
    bolts.clear();
    marks.clear();
    bursts.clear();
    smoke.clear();
    shards.clear();
    m_reach.clear();
}

void Plasma::advance(const WorldMap& map, double deltaSeconds)
{
    for (auto& mark : marks) {
        mark.age += deltaSeconds;
        follow(map, mark);
    }
    for (auto& burst : bursts) {
        burst.age += deltaSeconds;
    }
    for (auto& puff : smoke) {
        puff.age += deltaSeconds;
    }
    std::erase_if(smoke, [](const Puff& puff) { return puff.age >= puff.seconds; });
    std::erase_if(marks, [&map](const Mark& mark) {
        return (mark.door && map.doorOpenAmountAt(mark.door->first, mark.door->second) > 0.0)
            || (mark.stain == Stain::Crack && !map.glassAt(flat(mark.at), mark.at[1]));
    });
    const auto cell = static_cast<double>(map.getCellDx());
    for (auto& shard : shards) {
        shard.age += deltaSeconds;
        if (shard.lying) {
            continue;
        }
        shard.velocity[1] -= 5.0 * cell * deltaSeconds;
        shard.angle += shard.spin * deltaSeconds;
        const auto next = along(shard.at, shard.velocity, deltaSeconds);
        if (!insideLevel(map, next) || map.blocksShot(flat(shard.at), flat(next), shard.at[1])) {
            shard.velocity[0] = shard.velocity[2] = 0.0; // It drops along the wall.
        }
        shard.at = along(shard.at, shard.velocity, deltaSeconds);
        if (const auto ground = map.groundHeightAt(shard.at[0], shard.at[2]); shard.at[1] <= ground) {
            shard.at[1] = ground;
            shard.lying = true;
        }
    }
    std::erase_if(shards, [](const Shard& shard) { return shard.age >= kShardSeconds; });
    std::erase_if(bursts, [](const Burst& burst) { return burst.age >= burst.seconds(); });
}

void Plasma::burn(Mark mark)
{
    if (marks.size() >= kMaxMarks) {
        marks.erase(marks.begin());
    }
    marks.push_back(std::move(mark));
}

double Plasma::reachOf(const WorldModelMesh& mesh)
{
    const auto [entry, unknown] = m_reach.try_emplace(&mesh, 0.0);
    if (unknown) {
        for (const auto& vertex : mesh.vertices) {
            entry->second = (std::max)(entry->second,
                static_cast<double>(std::hypot(vertex.position[0], vertex.position[2])));
        }
    }
    return entry->second;
}

bool Plasma::clearView(const WorldMap& map, const Point& from, const Point& to)
{
    if (!insideLevel(map, to) || map.structureBlocksShot(flat(from), flat(to), from[1], to[1])) {
        return false;
    }
    return std::none_of(map.getModels().begin(), map.getModels().end(), [&](const WorldModel& model) {
        return model.collision && !model.backdrop && model.mesh && model.height > 0.0
            && !map.isCrushed(static_cast<std::size_t>(&model - map.getModels().data()))
            && distanceToSegment({ model.x, model.y }, from, to) <= reachOf(*model.mesh) * model.height
            && PlacedMesh(map, model).hit(from, to);
    });
}

std::optional<Plasma::Impact> Plasma::trace(const WorldMap& map, const Point& from, const Point& to,
    double markRadiusCells)
{
    const auto step = between(from, to);
    const auto at = [&](double share) { return along(from, step, share); };
    std::optional<Impact> impact;

    if (!insideLevel(map, to) || map.blocksShot(flat(from), flat(to), from[1], to[1])) {
        double free = 0.0, blocked = 1.0;
        for (int i = 0; i < 16; ++i) {
            const auto middle = (free + blocked) * 0.5;
            const auto point = at(middle);
            (!insideLevel(map, point) || map.blocksShot(flat(from), flat(point), from[1], point[1]) ? blocked : free) = middle;
        }
        impact = Impact{ .share = free };
        const auto point = at(blocked);
        const auto pane = map.glassAt(flat(point), point[1]);
        auto normal = wallNormal(map, at(free), step);
        if (pane) {
            const bool alongX = pane->east - pane->west > pane->south - pane->north;
            normal = alongX ? Point{ 0.0, 0.0, step[2] > 0.0 ? -1.0 : 1.0 } : Point{ step[0] > 0.0 ? -1.0 : 1.0, 0.0, 0.0 };
            impact->glass = { pane->row, pane->column };
            impact->mark = makeMark(map, point, normal, markRadiusCells,
                [&](const Point& place) { return map.glassAt(flat(place), place[1]).has_value(); });
        }
        const auto beyond = along(point, normal, -kProbe);
        impact->outside = !pane && !insideLevel(map, beyond);
        // The bounds of the furniture stop the shot too, but only a wall shows the burn.
        const auto supported = [&](const Point& place) {
            const auto inside = along(place, normal, -kProbe);
            const auto outside = along(place, normal, kProbe);
            const auto height = place[1] - map.groundHeightAt(outside[0], outside[2]);
            return height >= 0.0 && height <= map.getCellDy() && wallCovers(map, inside)
                && map.blocksLineOfSight(flat(outside), flat(inside));
        };
        if (!pane && !impact->outside && supported(point)) {
            const auto [row, column] = cellOf(map, beyond);
            const auto* block = map.blockAtCell(row, column);
            const bool door = block && block->door.enabled;
            // The panel of a hinged door is invisible: its leaf shows the mark. One that slides shows it while closed.
            if (!door || (map.doorOpenAmountAt(row, column) <= 0.0 && !hasLeaf(map, row, column))) {
                impact->mark = makeMark(map, point, normal, markRadiusCells, supported);
                if (door) {
                    impact->mark->door = { row, column };
                }
            }
        }
    }

    const auto last = impact ? impact->share : 1.0;
    const auto end = at(last);
    const auto ground = insideLevel(map, end) ? map.groundHeightAt(end[0], end[2]) : 0.0;
    const auto [endRow, endColumn] = cellOf(map, end);
    const auto* block = insideLevel(map, end) ? map.blockAtCell(endRow, endColumn) : nullptr;
    const bool hasCeiling = block && block->ceiling.present && block->ceiling.height > 0;
    const auto level = [&](double height, const Point& normal) {
        const auto share = std::abs(step[1]) > 1e-9 ? std::clamp((height - from[1]) / step[1], 0.0, last) : 0.0;
        auto point = at(share);
        point[1] = height;
        impact = Impact{ .share = share, .mark = makeMark(map, point, normal, markRadiusCells, [&](const Point& place) {
            return insideLevel(map, place) && !map.blocksLineOfSight(flat(point), flat(place))
                && (normal[1] < 0.0 || std::abs(map.groundHeightAt(place[0], place[2]) - height) < 1.0);
        }) };
    };
    if (end[1] <= ground) {
        level(ground, { 0.0, 1.0, 0.0 });
    }
    else if (hasCeiling && end[1] >= block->ceiling.height) {
        level(block->ceiling.height, { 0.0, -1.0, 0.0 });
    }

    // A box taller than the eyes, or the panel of a hinged door, stops the shot just before the object inside it.
    const auto distance = std::hypot(step[0], step[1], step[2]);
    const bool insideBox = impact && !impact->mark && !impact->outside && distance > 0.0;
    const auto reach = impact ? impact->share + (insideBox ? map.getCellDx() / distance : 0.0) : 1.0;
    const auto farEnd = at(reach);
    std::optional<ModelHit> nearest;
    const WorldModel* target = nullptr;
    for (const auto& model : map.getModels()) {
        if (model.backdrop || !model.mesh || model.height <= 0.0
            || map.isCrushed(static_cast<std::size_t>(&model - map.getModels().data()))) {
            continue;
        }
        if (distanceToSegment({ model.x, model.y }, from, farEnd) > reachOf(*model.mesh) * model.height) {
            continue;
        }
        if (auto hit = PlacedMesh(map, model).hit(from, farEnd); hit && (!nearest || hit->share < nearest->share)) {
            nearest = hit;
            target = &model;
        }
    }
    if (nearest) {
        const auto point = along(from, step, nearest->share * reach);
        const auto& normal = nearest->normal;
        const PlacedMesh mesh(map, *target);
        impact = Impact{ .share = nearest->share * reach, .mark = makeMark(map, point, normal, markRadiusCells, [&](const Point& place) {
            return mesh.hit(along(place, normal, kProbe), along(place, normal, -kProbe)).has_value();
        }) };
        if (target->swingDegrees != 0.0) {
            impact->mark->leaf = static_cast<std::size_t>(target - map.getModels().data());
            impact->mark->leafDegrees = map.leafAngle(*target);
        }
    }
    return impact;
}
