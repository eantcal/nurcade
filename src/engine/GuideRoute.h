// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "WorldMap.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <functional>
#include <optional>
#include <vector>

// Reserve the approach until the player steps into the cabin.
// Coordinates here are in cells relative to the center of the cabin.
struct GuideLift {
    using Point = WorldMap::Point2d;
    Point center;
    Point outward;
    double cell;

    Point outside(double forward, double side) const {
        return { center.first + cell * (forward * outward.first - side * outward.second),
                 center.second + cell * (forward * outward.second + side * outward.first) };
    }

    bool contains(Point p) const {
        return std::abs(p.first - center.first) <= cell * 0.5
            && std::abs(p.second - center.second) <= cell * 0.5;
    }

    double side(Point p) const {
        return ((p.second - center.second) * outward.first
            - (p.first - center.first) * outward.second) / cell;
    }

    double forward(Point p) const {
        return ((p.first - center.first) * outward.first
            + (p.second - center.second) * outward.second) / cell;
    }

    // Board along the free edge of the cabin, keeping the center aisle clear.
    double boardingSide(Point player, Point guide) const {
        if (std::abs(side(player)) > 0.05) return side(player) > 0 ? -1 : 1;
        return side(guide) < 0 ? -1 : 1;
    }

    static constexpr double laneOffset = 0.32;
    static constexpr double seatDepth = 0.28; // Negative at the back.
    Point seat(double sign, double depth = seatDepth) const { return outside(depth, laneOffset * sign); }
    bool readyToDepart(Point guide) const {
        return contains(guide) && forward(guide) <= 0.38;
    }

    bool blocks(Point a, Point b, double radius) const {
        const auto x = forward(a), y = side(a);
        const auto u = forward(b), v = side(b);
        const double r = radius / cell;
        double enter = 0, leave = 1;
        const auto clip = [&](double start, double end, double low, double high) {
            if (start == end) return start >= low && start <= high;
            double first = (low - start) / (end - start), last = (high - start) / (end - start);
            if (first > last) std::swap(first, last);
            enter = (std::max)(enter, first);
            leave = (std::min)(leave, last);
            return enter <= leave;
        };
        return clip(x, u, -0.5 - r, 1.15 + r) && clip(y, v, -0.5 - r, 0.5 + r);
    }
};

// Plan through doors the player can open. Actual motion still waits for them.
inline std::vector<WorldMap::Point2d> guideRoute(const WorldMap& map,
    WorldMap::Point2d start, WorldMap::Point2d target, double bodyRadius = 0,
    const GuideLift* lift = nullptr, std::optional<WorldMap::DoorPolicy> policy = {},
    const std::function<bool(WorldMap::Point2d, WorldMap::Point2d)>& allowed = {})
{
    using Point = WorldMap::Point2d;
    const double dx = map.getCellDx() / 4.0, dy = map.getCellDy() / 4.0;
    const double radius = bodyRadius > 0 ? bodyRadius : (std::min)(dx, dy) * 0.5;
    const auto clear = [&](Point a, Point b) {
        return (!lift || !lift->blocks(a, b, radius)) && !map.blocksMovement(a, b, radius,
            policy.value_or(bodyRadius > 0 ? WorldMap::DoorPolicy::GuidePlan : WorldMap::DoorPolicy::PlanRoute))
            && (!allowed || allowed(a, b));
    };
    if (clear(start, target)) return { target };

    const int width = map.getColCount() * 4, height = map.getRowCount() * 4;
    const auto point = [&](int id) -> Point { return { (id % width) * dx, (id / width) * dy }; };
    const auto distance = [](Point a, Point b) { return std::hypot(a.first - b.first, a.second - b.second); };
    using Entry = std::pair<double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    std::vector<double> cost(width * height, INFINITY);
    std::vector<int> parent(width * height, -1);
    std::vector<bool> visited(width * height);
    auto expand = [&](Point origin, int previous) {
        const int col = int(std::round(origin.first / dx)), row = int(std::round(origin.second / dy));
        for (int y = (std::max)(0, row - 1); y <= (std::min)(height - 1, row + 1); ++y) {
            for (int x = (std::max)(0, col - 1); x <= (std::min)(width - 1, col + 1); ++x) {
                const int next = y * width + x;
                if (visited[next]) continue;
                const auto p = point(next);
                const double candidate = (previous < 0 ? 0 : cost[previous]) + distance(origin, p);
                if (candidate >= cost[next] || !clear(origin, p)) continue;
                parent[next] = previous;
                cost[next] = candidate;
                open.emplace(candidate + distance(p, target), next);
            }
        }
    };
    expand(start, -1);
    while (!open.empty()) {
        int id = open.top().second;
        open.pop();
        if (visited[id]) continue;
        visited[id] = true;
        const auto p = point(id);
        if (distance(p, target) <= 2 * (std::max)(dx, dy) && clear(p, target)) {
            std::vector<Point> path{ target };
            for (; id >= 0; id = parent[id]) path.push_back(point(id));
            std::vector<Point> turns;
            while (!path.empty()) {
                auto end = std::find_if(path.begin(), path.end(), [&](Point q) { return clear(start, q); });
                if (end == path.end()) return {};
                turns.push_back(start = *end);
                path.erase(end, path.end());
            }
            return turns;
        }
        expand(p, id);
    }
    return {};
}
