// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "LogoPicture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

struct Part {
    std::uint32_t at;
    double share;
};

// The pixels of the source under each pixel of the result.
std::vector<std::vector<Part>> partsOf(std::uint32_t source, int result)
{
    std::vector<std::vector<Part>> parts(static_cast<std::size_t>(result));
    const auto step = static_cast<double>(source) / result;
    for (int i = 0; i < result; ++i) {
        const auto from = i * step, to = from + step;
        for (auto at = static_cast<std::uint32_t>(from); at < source && at < to; ++at) {
            const auto share = (std::min(to, at + 1.0) - std::max(from, static_cast<double>(at))) / step;
            if (share > 1e-9) {
                parts[static_cast<std::size_t>(i)].push_back({ at, share });
            }
        }
    }
    return parts;
}

} // namespace

Texture logoPicture(const Texture& image, int width, int height, const std::function<HudColor(int row)>& behind)
{
    if (image.empty() || width <= 0 || height <= 0) {
        return {};
    }
    Texture result(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    const auto columns = partsOf(image.width(), width);
    const auto rows = partsOf(image.height(), height);
    for (std::uint32_t y = 0; y < result.height(); ++y) {
        const auto back = behind(static_cast<int>(y));
        for (std::uint32_t x = 0; x < result.width(); ++x) {
            // Red, green and blue count as much as they are opaque.
            std::array<double, 3> color{};
            double opaque = 0.0;
            for (const auto& row : rows[y]) {
                for (const auto& column : columns[x]) {
                    const auto pixel = image.getPixel(column.at, row.at);
                    const auto weight = row.share * column.share * (image.hasAlpha() ? (pixel >> 24) / 255.0 : 1.0);
                    opaque += weight;
                    for (std::size_t c = 0; c < 3; ++c) {
                        color[c] += weight * (pixel >> (16 - 8 * c) & 0xff);
                    }
                }
            }
            Texture::Pixel pixel = 0xff000000u;
            for (std::size_t c = 0; c < 3; ++c) {
                const auto shift = 16 - 8 * c;
                const auto value = std::lround(color[c] + (1.0 - opaque) * (back >> shift & 0xff));
                pixel |= static_cast<Texture::Pixel>(std::clamp(value, 0L, 255L)) << shift;
            }
            result.setPixel(x, y, pixel);
        }
    }
    return result;
}

HudRect fitted(const Texture& image, const HudRect& area)
{
    if (image.empty() || area.width() <= 0 || area.height() <= 0) {
        return { area.left, area.top, area.left, area.top };
    }
    const auto scale = std::min(static_cast<double>(area.width()) / image.width(), static_cast<double>(area.height()) / image.height());
    return { area.left, area.top, area.left + static_cast<int>(std::lround(image.width() * scale)),
        area.top + static_cast<int>(std::lround(image.height() * scale)) };
}
