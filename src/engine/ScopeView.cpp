// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "ScopeView.h"

#include <algorithm>
#include <cmath>

std::shared_ptr<const Texture> drawScope(int width, int height)
{
    auto image = std::make_shared<Texture>(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    image->setHasAlpha(true);
    const auto radius = 0.46 * height;
    const auto thin = (std::max)(0.55, height / 1500.0); // Half the width of a hair.
    const auto covered = [](double distance, double half) { return std::clamp(half + 0.5 - distance, 0.0, 1.0); };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto dx = x + 0.5 - width * 0.5, dy = y + 0.5 - height * 0.5;
            const auto away = std::hypot(dx, dy) / radius;
            // The glass darkens toward the tube.
            const auto edge = std::clamp((away - 0.80) / 0.20, 0.0, 1.0);
            auto alpha = (std::max)(0.04, edge * edge * (3.0 - 2.0 * edge));
            double red = 0.0, green = 0.0, blue = 0.0;
            if (away < 1.0) {
                const auto ax = std::abs(dx), ay = std::abs(dy);
                const auto gap = radius * 0.02;
                auto hair = 0.0;
                if ((std::max)(ax, ay) > gap) {
                    hair = (std::max)(covered(ax, thin), covered(ay, thin));
                }
                if ((std::max)(ax, ay) > radius * 0.55) {
                    hair = (std::max)(hair, (std::max)(covered(ax, radius * 0.009), covered(ay, radius * 0.009)));
                }
                // Marks to judge the distance.
                const auto step = radius * 0.1;
                const auto mark = [&](double along, double across) {
                    const auto nearest = std::round(along / step);
                    return nearest >= 1.0 && nearest <= 5.0 && across < radius * 0.018
                        ? covered(std::abs(along - nearest * step), thin) : 0.0;
                };
                hair = (std::max)({ hair, mark(ax, ay), mark(ay, ax) });
                alpha = (std::max)(alpha, hair * 0.92);
                if (const auto dot = covered(std::hypot(dx, dy), radius * 0.0065); dot > 0.0) {
                    alpha = (std::max)(alpha, dot);
                    red = 255.0 * dot;
                    green = blue = 36.0 * dot;
                }
            }
            else if (away < 1.035) {
                // Light on the rim of the tube.
                const auto rim = std::sin((away - 1.0) / 0.035 * 3.14159265) * (0.55 - 0.45 * dy / (away * radius));
                red = green = blue = 62.0 * rim;
                blue += 6.0 * rim;
            }
            image->setPixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y),
                static_cast<Texture::Pixel>(alpha * 255.0 + 0.5) << 24 | static_cast<Texture::Pixel>(red) << 16
                    | static_cast<Texture::Pixel>(green) << 8 | static_cast<Texture::Pixel>(blue));
        }
    }
    return image;
}
