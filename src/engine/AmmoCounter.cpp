// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "AmmoCounter.h"

#include <algorithm>
#include <cmath>

namespace {

// Segments in the usual order: top, right above, right below, bottom, left below, left above, middle.
constexpr std::array<unsigned, 10> kDigits{ 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };

// How much of a point of a digit is lit. Both coordinates go from zero to one, downward.
bool lit(unsigned segments, double x, double y) noexcept
{
    constexpr double half = 0.085;
    const auto bar = [&](unsigned segment, double x0, double y0, double x1, double y1) {
        if (!(segments >> segment & 1u)) {
            return false;
        }
        const bool flat = y0 == y1;
        const auto across = flat ? std::abs(y - y0) * 1.35 : std::abs(x - x0);
        const auto along = flat ? (std::max)(x0 - x, x - x1) : (std::max)(y0 - y, y - y1) * 1.35;
        return across <= half && along <= half - across; // Pointed ends.
    };
    return bar(0, 0.16, 0.08, 0.84, 0.08) || bar(1, 0.84, 0.10, 0.84, 0.48) || bar(2, 0.84, 0.52, 0.84, 0.90)
        || bar(3, 0.16, 0.92, 0.84, 0.92) || bar(4, 0.16, 0.52, 0.16, 0.90) || bar(5, 0.16, 0.10, 0.16, 0.48)
        || bar(6, 0.16, 0.50, 0.84, 0.50);
}

} // namespace

void drawAmmoCounter(Texture& frame, const CounterCorners& corners, int rounds, int digits, Color color)
{
    digits = std::clamp(digits, 1, 4);
    std::array<unsigned, 4> shown{};
    for (int i = digits - 1, left = (std::max)(0, rounds); i >= 0; --i, left /= 10) {
        shown[static_cast<std::size_t>(i)] = kDigits[static_cast<std::size_t>(left % 10)];
    }

    // The projective map from the unit square to the four corners, and its inverse (Heckbert, 1989).
    const auto& [a, b, c, d] = corners;
    const auto sx = a[0] - b[0] + c[0] - d[0], sy = a[1] - b[1] + c[1] - d[1];
    const auto dx1 = b[0] - c[0], dx2 = d[0] - c[0], dy1 = b[1] - c[1], dy2 = d[1] - c[1];
    const auto area = dx1 * dy2 - dx2 * dy1;
    if (std::abs(area) < 1.0e-6) {
        return;
    }
    const auto g = (sx * dy2 - dx2 * sy) / area, h = (dx1 * sy - sx * dy1) / area;
    const std::array m{ b[0] - a[0] + g * b[0], d[0] - a[0] + h * d[0], a[0],
        b[1] - a[1] + g * b[1], d[1] - a[1] + h * d[1], a[1], g, h, 1.0 };
    const std::array back{ m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
        m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
        m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3] };

    const auto [left, right] = std::minmax({ a[0], b[0], c[0], d[0] });
    const auto [top, bottom] = std::minmax({ a[1], b[1], c[1], d[1] });
    const auto lastX = (std::min)(static_cast<int>(frame.width()) - 1, static_cast<int>(std::ceil(right)));
    const auto lastY = (std::min)(static_cast<int>(frame.height()) - 1, static_cast<int>(std::ceil(bottom)));
    constexpr int samples = 4;
    for (int y = (std::max)(0, static_cast<int>(top)); y <= lastY; ++y) {
        for (int x = (std::max)(0, static_cast<int>(left)); x <= lastX; ++x) {
            int covered = 0;
            for (int i = 0; i < samples * samples; ++i) {
                const auto px = x + (i % samples + 0.5) / samples, py = y + (i / samples + 0.5) / samples;
                const auto w = back[6] * px + back[7] * py + back[8];
                const auto u = (back[0] * px + back[1] * py + back[2]) / w * digits;
                const auto v = (back[3] * px + back[4] * py + back[5]) / w;
                if (u >= 0.0 && u < digits && v >= 0.0 && v <= 1.0) {
                    const auto digit = static_cast<std::size_t>(u);
                    covered += lit(shown[digit], (u - static_cast<double>(digit) - 0.5) * 1.12 + 0.5, v);
                }
            }
            if (covered == 0) {
                continue;
            }
            const auto before = frame.getPixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y));
            Color result = before & 0xFF000000u;
            for (const int shift : { 0, 8, 16 }) {
                const auto from = static_cast<int>(before >> shift & 0xFFu), to = static_cast<int>(color >> shift & 0xFFu);
                result |= static_cast<Color>(from + (to - from) * covered / (samples * samples)) << shift;
            }
            frame.setPixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y), result);
        }
    }
}
