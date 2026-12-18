// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "WorldMap.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// RG = tangent normal XY (V points down), B = cavity visibility, A = perceptual roughness.
// Derive shallow paint wear from local contrast, not absolute color. Panel recesses
// have an independent depth so a dark blue panel stays flat between joints.
inline std::vector<std::array<uint8_t, 4>> buildWallDetail(const Texture& source, WallMaterial material)
{
    const int width = static_cast<int>(source.width());
    const int height = static_cast<int>(source.height());
    const auto count = static_cast<size_t>(width) * height;
    std::vector<std::array<uint8_t, 4>> detail(count);
    if (!count) return detail;

    std::vector<float> luma(count), relief(count);
    for (size_t i = 0; i < count; ++i) {
        const auto c = source.pixels()[i];
        luma[i] = (0.2126f * ((c >> 16) & 255) + 0.7152f * ((c >> 8) & 255)
            + 0.0722f * (c & 255)) / 255.0f;
    }
    const auto sample = [&](const auto& data, int x, int y) {
        return data[static_cast<size_t>(std::clamp(y, 0, height - 1)) * width + std::clamp(x, 0, width - 1)];
    };
    const auto byte = [](float x) {
        return static_cast<uint8_t>(255.0f * std::clamp(x, 0.0f, 1.0f) + 0.5f);
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto i = static_cast<size_t>(y) * width + x;
            const float mean = (sample(luma, x - 3, y) + sample(luma, x + 3, y)
                + sample(luma, x, y - 3) + sample(luma, x, y + 3)) * 0.25f;
            const float wear = std::clamp(luma[i] - mean, -0.22f, 0.22f);
            float joint = 0;
            if (material.panels) {
                const float u = (x + 0.5f) * material.panels / width;
                const float distance = std::abs(u - std::round(u)) * width / material.panels;
                joint = (std::max)(0.0f, 1.0f - distance / 3.5f);
            }
            relief[i] = material.relief * (2.1f * wear - 1.65f * joint);
            detail[i][2] = byte(1.0f + (std::min)(0.0f, relief[i]) * 0.32f);
            detail[i][3] = byte((std::max)(0.07f, material.roughness + 0.28f * joint - 0.9f * wear));
        }
    }
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const float nx = (sample(relief, x - 1, y) - sample(relief, x + 1, y)) * 0.5f;
            const float ny = (sample(relief, x, y - 1) - sample(relief, x, y + 1)) * 0.5f;
            const float scale = 0.5f / std::sqrt(1.0f + nx * nx + ny * ny);
            auto& out = detail[static_cast<size_t>(y) * width + x];
            out[0] = byte(0.5f + nx * scale);
            out[1] = byte(0.5f + ny * scale);
        }
    }
    return detail;
}
