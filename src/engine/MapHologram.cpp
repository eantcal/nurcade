// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#include "MapHologram.h"

#include "Combat.h"
#include "Lifts.h"
#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace {

struct Point {
    double x;
    double y;
};

constexpr HudColor kLight = hudRgb(88, 226, 255);
constexpr HudColor kTarget = hudRgb(255, 208, 72);

// Smooth shapes over a transparent picture. Straight alpha, BGRA in memory.
class Painter {
public:
    explicit Painter(Texture& image) : m_image(image) {}

    void blend(int x, int y, HudColor color, double alpha)
    {
        if (alpha <= 0 || x < 0 || y < 0 || x >= int(m_image.width()) || y >= int(m_image.height())) return;
        auto& pixel = m_image.pixels()[x + std::size_t(y) * m_image.width()];
        const auto below = (pixel >> 24) / 255.0;
        alpha = std::min(alpha, 1.0);
        const auto total = alpha + below * (1 - alpha);
        const auto mix = [&](int old, int added) {
            return std::uint32_t(std::lround((added * alpha + old * below * (1 - alpha)) / total));
        };
        pixel = std::uint32_t(std::lround(total * 255)) << 24 | mix(pixel >> 16 & 255, color >> 16 & 255) << 16
            | mix(pixel >> 8 & 255, color >> 8 & 255) << 8 | mix(pixel & 255, color & 255);
    }

    void fill(double left, double top, double right, double bottom, HudColor color, double alpha)
    {
        for (int y = int(std::floor(top)); y < int(std::ceil(bottom)); ++y) {
            const auto rows = std::min(bottom, y + 1.0) - std::max(top, double(y));
            for (int x = int(std::floor(left)); x < int(std::ceil(right)); ++x) {
                blend(x, y, color, alpha * rows * (std::min(right, x + 1.0) - std::max(left, double(x))));
            }
        }
    }

    void disc(Point c, double radius, HudColor color, double alpha)
    {
        shape({ c.x - radius, c.y - radius }, { c.x + radius, c.y + radius }, color, alpha,
            [&](Point p) { return std::hypot(p.x - c.x, p.y - c.y) - radius; });
    }

    void ring(Point c, double radius, double width, HudColor color, double alpha)
    {
        const auto outer = radius + width;
        shape({ c.x - outer, c.y - outer }, { c.x + outer, c.y + outer }, color, alpha,
            [&](Point p) { return std::abs(std::hypot(p.x - c.x, p.y - c.y) - radius) - width / 2; });
    }

    void line(Point a, Point b, double width, HudColor color, double alpha)
    {
        const auto dx = b.x - a.x, dy = b.y - a.y;
        const auto length2 = std::max(dx * dx + dy * dy, 1e-9);
        shape({ std::min(a.x, b.x) - width, std::min(a.y, b.y) - width },
            { std::max(a.x, b.x) + width, std::max(a.y, b.y) + width }, color, alpha, [&](Point p) {
                const auto t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
                return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy) - width / 2;
            });
    }

    // Convex corners in clockwise order on the screen.
    void polygon(std::span<const Point> corners, HudColor color, double alpha)
    {
        auto low = corners.front(), high = corners.front();
        for (const auto& c : corners) {
            low = { std::min(low.x, c.x), std::min(low.y, c.y) };
            high = { std::max(high.x, c.x), std::max(high.y, c.y) };
        }
        shape(low, high, color, alpha, [&](Point p) {
            auto outside = -1e9;
            for (std::size_t i = 0; i < corners.size(); ++i) {
                const auto a = corners[i], b = corners[(i + 1) % corners.size()];
                outside = std::max(outside, ((b.y - a.y) * (p.x - a.x) - (b.x - a.x) * (p.y - a.y))
                    / std::hypot(b.x - a.x, b.y - a.y));
            }
            return outside;
        });
    }

private:
    template <typename Distance>
    void shape(Point low, Point high, HudColor color, double alpha, Distance&& distance)
    {
        for (int y = int(std::floor(low.y)) - 1; y <= int(std::ceil(high.y)); ++y) {
            for (int x = int(std::floor(low.x)) - 1; x <= int(std::ceil(high.x)); ++x) {
                blend(x, y, color, alpha * std::clamp(0.5 - distance({ x + 0.5, y + 0.5 }), 0.0, 1.0));
            }
        }
    }

    Texture& m_image;
};

bool isWall(const WorldMap& map, int row, int column)
{
    if (row < 0 || column < 0 || row >= int(map.getRowCount()) || column >= int(map.getColCount())) return false;
    if (const auto* block = map.blockAtCell(row, column)) {
        return !block->door.enabled && (block->hasAnyCollidingSpan || block->hasAnySolidSpan);
    }
    return MapCell::hasSolidWall(map[std::uint32_t(row)][std::uint32_t(column)]);
}

void drawActorsAndSupplies(Painter& paint, const MinimapView& view, auto&& place)
{
    for (const auto& actor : view.combat.actors) {
        const auto* sprite = view.sprites.get(actor.spriteIndex);
        if (!actor.dead && !actor.harmless() && (actor.maxHealth <= 0 || actor.health > 0) && sprite && sprite->visible) {
            paint.disc(place(sprite->x, sprite->y), 5, hudRgb(255, 96, 48), 1);
        }
    }
    for (const auto& info : view.combat.props) {
        const auto* sprite = view.sprites.get(info.spriteIndex);
        if (info.consumed || !sprite || !sprite->visible) continue;
        const auto [x, y] = place(sprite->x, sprite->y);
        if (isKeyPickup(info)) {
            paint.polygon(std::array<Point, 4>{{ { x, y - 8 }, { x + 8, y }, { x, y + 8 }, { x - 8, y } }},
                keyColor(info.keyId), 1);
        }
        else if (view.kit.mapShowsSupplies && isMedikitPickup(info)) {
            paint.line({ x - 5, y }, { x + 5, y }, 4, hudRgb(64, 255, 126), 1);
            paint.line({ x, y - 5 }, { x, y + 5 }, 4, hudRgb(64, 255, 126), 1);
        }
        else if (view.kit.mapShowsSupplies && view.combat.offersWeapon(info)) {
            paint.polygon(std::array<Point, 3>{{ { x, y - 8 }, { x + 7, y + 5 }, { x - 7, y + 5 } }},
                hudRgb(225, 250, 255), 1);
        }
    }
}

// Dashes that run toward the destination.
void drawRoute(Painter& paint, const std::vector<Point>& points, double seconds)
{
    constexpr double dash = 9, period = 16;
    auto offset = std::fmod(seconds * 30, period) - period;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const auto a = points[i - 1], b = points[i];
        const auto length = std::hypot(b.x - a.x, b.y - a.y);
        if (length <= 0) continue;
        const auto at = [&](double t) { return Point{ a.x + (b.x - a.x) * t / length, a.y + (b.y - a.y) * t / length }; };
        for (; offset < length; offset += period) {
            if (offset + dash > 0) paint.line(at(std::max(0.0, offset)), at(std::min(length, offset + dash)), 3.5, kTarget, 0.95);
        }
        offset -= length;
        if (offset > 0) offset -= period;
    }
}

} // namespace

void paintMapHologram(Texture& image, const MinimapView& view,
    const std::vector<std::pair<double, double>>& route, double seconds)
{
    if (image.width() != kHologramWidth || image.height() != kHologramHeight) {
        image.resize(kHologramWidth, kHologramHeight);
    }
    image.setHasAlpha(true);
    // Transparent cyan. The filter must not pull in a dark edge.
    std::fill_n(image.pixels(), std::size_t(kHologramWidth) * kHologramHeight,
        std::uint32_t(kLight));

    const auto& map = view.map;
    const auto rows = int(map.getRowCount()), columns = int(map.getColCount());
    if (rows <= 0 || columns <= 0) return;

    Painter paint(image);
    constexpr double size = kHologramWidth;
    constexpr double margin = 14;
    const auto cell = (size - 2 * margin) / std::max(rows, columns);
    const auto left = (size - cell * columns) / 2, top = (size - cell * rows) / 2;

    // Light from the lens at the bottom center.
    for (int y = kHologramWidth; y < kHologramHeight; ++y) {
        const auto down = double(y - kHologramWidth) / (kHologramHeight - kHologramWidth);
        const auto half = size / 2 * (0.94 - 0.91 * down);
        for (int x = 0; x < kHologramWidth; ++x) {
            const auto side = std::abs(x + 0.5 - size / 2) / half;
            if (side < 1) paint.blend(x, y, kLight, (0.05 + 0.4 * down * down) * (1 - side * side * 0.6));
        }
    }

    paint.fill(2, 2, size - 2, size - 2, hudRgb(4, 30, 44), 0.5);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const auto x = left + column * cell, y = top + row * cell;
            if (isWall(map, row, column)) {
                paint.fill(x, y, x + cell, y + cell, hudRgb(40, 150, 190), 0.5);
                // A bright outline where the wall meets the floor.
                if (row > 0 && !isWall(map, row - 1, column)) paint.fill(x, y, x + cell, y + 1.6, kLight, 0.95);
                if (row + 1 < rows && !isWall(map, row + 1, column)) paint.fill(x, y + cell - 1.6, x + cell, y + cell, kLight, 0.95);
                if (column > 0 && !isWall(map, row, column - 1)) paint.fill(x, y, x + 1.6, y + cell, kLight, 0.95);
                if (column + 1 < columns && !isWall(map, row, column + 1)) paint.fill(x + cell - 1.6, y, x + cell, y + cell, kLight, 0.95);
            }
            else if (const auto* block = map.blockAtCell(row, column); block && block->door.enabled) {
                const auto& key = block->door.requiredKey;
                const auto inset = cell * 0.2;
                paint.fill(x + inset, y + inset, x + cell - inset, y + cell - inset,
                    key.empty() ? hudRgb(150, 240, 255) : keyColor(key), map.doorOpenAmountAt(row, column) > 0.75 ? 0.35 : 0.85);
            }
            if (const auto* block = map.blockAtCell(row, column)) {
                for (const auto& wall : block->wallSegments) {
                    if (wall.collision) {
                        paint.line({ x + wall.from[0] * cell, y + wall.from[1] * cell },
                            { x + wall.to[0] * cell, y + wall.to[1] * cell }, 2, kLight, 0.95);
                    }
                }
            }
            if (view.lifts.startsAt(view.layer, map, row, column)) {
                const Point center{ x + cell / 2, y + cell / 2 };
                paint.disc(center, cell * 0.36, hudRgb(150, 112, 250), 0.95);
                paint.ring(center, cell * 0.36, 1.5, hudRgb(235, 225, 255), 1);
            }
        }
    }

    const auto place = [&](double x, double y) {
        return Point{ left + x / map.getCellDx() * cell, top + y / map.getCellDy() * cell };
    };
    if (view.kit.mapShowsActors) drawActorsAndSupplies(paint, view, place);

    const auto& player = view.player;
    const auto you = place(player.getX(), player.getY());
    const auto pulse = seconds - std::floor(seconds);
    if (!route.empty()) {
        std::vector<Point> points{ you };
        for (const auto& [x, y] : route) points.push_back(place(x, y));
        drawRoute(paint, points, seconds);
        const auto goal = points.back();
        paint.ring(goal, 7 + 11 * pulse, 2.5, kTarget, 1 - pulse);
        paint.ring(goal, 8, 2.5, kTarget, 1);
        paint.disc(goal, 3.5, kTarget, 1);
    }

    const auto ray = (player.getAlpha() + player.degHalfVisual()) % player.deg360();
    const auto heading = double(ray) / player.deg360() * 2 * std::numbers::pi;
    const auto c = std::cos(heading), s = std::sin(heading);
    const auto turned = [&](double forward, double side) {
        return Point{ you.x + forward * c - side * s, you.y + forward * s + side * c };
    };
    paint.disc(you, 15, hudRgb(0, 20, 30), 0.55);
    paint.polygon(std::array{ turned(15, 0), turned(-9, 9), turned(-9, -9) }, hudRgb(255, 255, 255), 1);

    // The frame, a mark for north and the interference of the projection.
    for (const auto& [x, y, dx, dy] : { std::array{ 3.0, 3.0, 1.0, 1.0 }, { size - 3, 3.0, -1.0, 1.0 },
             { 3.0, size - 3, 1.0, -1.0 }, { size - 3, size - 3, -1.0, -1.0 } }) {
        paint.line({ x, y }, { x + 34 * dx, y }, 3, kLight, 1);
        paint.line({ x, y }, { x, y + 34 * dy }, 3, kLight, 1);
    }
    const auto middle = size / 2;
    paint.polygon(std::array<Point, 3>{{ { middle, 1 }, { middle + 7, 12 }, { middle - 7, 12 } }}, kLight, 1);

    const auto sweep = std::fmod(seconds * 0.35, 1.0) * size;
    for (int y = 0; y < kHologramWidth; ++y) {
        const auto behind = std::fmod(sweep - y + size, size);
        const auto strength = (y % 4 < 2 ? 1.0 : 0.82) * (1.0 + 0.25 * std::max(0.0, 1 - behind / 40));
        for (int x = 0; x < kHologramWidth; ++x) {
            auto& pixel = image.pixels()[x + std::size_t(y) * kHologramWidth];
            pixel = (pixel & 0xffffff) | std::uint32_t(std::min(255.0, (pixel >> 24) * strength)) << 24;
        }
    }
}
