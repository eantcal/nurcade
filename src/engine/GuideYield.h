// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

// Keeps the guide out of the player's way. Distances are in world units.
class GuideYield {
public:
    using Point = WorldMap::Point2d;

    GuideYield() = default;
    explicit GuideYield(double cell) : m_cell(cell) {}

    // Follows the player, so the guide can step aside before they arrive.
    void observe(Point player, double seconds)
    {
        if (seconds <= 0) return;
        if (m_player) {
            const Point step{ player.first - m_player->first, player.second - m_player->second };
            if (std::hypot(step.first, step.second) > 0.5 * m_cell) {
                m_velocity = {}; // A lift or a save point moved the player.
            }
            else {
                const auto blend = (std::min)(1.0, seconds * 12);
                m_velocity.first += blend * (step.first / seconds - m_velocity.first);
                m_velocity.second += blend * (step.second / seconds - m_velocity.second);
            }
        }
        m_player = player;
    }

    double playerSpeed() const { return std::hypot(m_velocity.first, m_velocity.second); }

    // Free space between a point and the place the player is about to walk through.
    double clearance(Point p) const
    {
        return m_player ? distanceToSegment(p, *m_player, ahead()) : INFINITY;
    }

    bool inTheWay(Point p, double radius) const { return clearance(p) < radius + kRoom * m_cell; }

    // The best spot behind or beside the guide. Nothing when every direction is worse.
    // open(from, to) tells whether the guide fits along a straight line.
    template <typename Open>
    std::optional<Point> retreat(Point here, Open&& open) const
    {
        if (!m_player) return std::nullopt;
        const auto apart = distance(here, *m_player);
        const auto value = [&](Point p, double step) {
            // Prefer a short step that does not cross in front of the player's eyes.
            const auto crossing = (std::max)(0.0, apart - distanceToSegment(*m_player, here, p));
            return (std::min)(clearance(p), 0.6 * m_cell) - 0.2 * step - 0.8 * crossing;
        };
        std::optional<Point> best;
        auto bestValue = (std::min)(clearance(here), 0.6 * m_cell) + 0.01 * m_cell;
        for (double step : { 0.15, 0.3, 0.5, 0.75, 1.1 }) {
            for (int i = 0; i < 16; ++i) {
                const auto angle = i * std::numbers::pi / 8;
                const Point p{ here.first + step * m_cell * std::cos(angle), here.second + step * m_cell * std::sin(angle) };
                const auto score = value(p, step * m_cell);
                if (score <= bestValue || !open(here, p)) continue;
                best = p;
                bestValue = score;
            }
        }
        return best;
    }

private:
    static constexpr double kRoom = 0.27; // The player's body and a little air.
    static constexpr double kSecondsAhead = 0.45;

    static double distance(Point a, Point b) { return std::hypot(a.first - b.first, a.second - b.second); }

    static double distanceToSegment(Point p, Point a, Point b)
    {
        const auto dx = b.first - a.first, dy = b.second - a.second;
        const auto length2 = dx * dx + dy * dy;
        const auto t = length2 > 0
            ? std::clamp(((p.first - a.first) * dx + (p.second - a.second) * dy) / length2, 0.0, 1.0) : 0.0;
        return distance(p, { a.first + t * dx, a.second + t * dy });
    }

    Point ahead() const
    {
        const auto reach = (std::min)(kSecondsAhead, 0.8 * m_cell / (std::max)(playerSpeed(), 1.0));
        return { m_player->first + m_velocity.first * reach, m_player->second + m_velocity.second * reach };
    }

    double m_cell = 1.0;
    std::optional<Point> m_player;
    Point m_velocity{};
};
