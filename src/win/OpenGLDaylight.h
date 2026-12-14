// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "OpenGLRenderer.h"

#include <array>
#include <cmath>
#include <numbers>

namespace daylight {

using Vec3 = std::array<float, 3>;

struct Sun {
    Vec3 direction;
    Vec3 direct;
    Vec3 ambient;
};

inline Sun preset(OpenGLSolarTime time)
{
    constexpr float radians = std::numbers::pi_v<float> / 180.0f;
    struct Hour {
        float azimuth, elevation;
        Vec3 direct, ambient;
    };
    constexpr std::array hours{
        Hour{ 130, 23, { 0.79f, 0.66f, 0.51f }, { 0.61f, 0.67f, 0.77f } },
        Hour{ 202, 61, { 0.80f, 0.78f, 0.73f }, { 0.69f, 0.75f, 0.83f } },
        Hour{ 263, 7, { 1.1f, 0.71f, 0.39f }, { 0.48f, 0.52f, 0.64f } },
    };
    const auto& hour = hours[static_cast<std::size_t>(time)];
    const float azimuth = hour.azimuth * radians;
    const float elevation = hour.elevation * radians;
    const float horizontal = std::cos(elevation);
    return { { horizontal * std::cos(azimuth), std::sin(elevation), horizontal * std::sin(azimuth) },
        hour.direct, hour.ambient };
}

inline std::array<float, 16> shadowMatrix(const Vec3& sun, const Vec3& center, const Vec3& halfExtents)
{
    const auto [x, y, z] = sun;
    const float horizontal = std::hypot(x, z);
    // Rays travel along -sun. Fit the orthographic shadow volume to the map bounds.
    const std::array<Vec3, 3> axes{
        Vec3{ -z / horizontal, 0.0f, x / horizontal },
        Vec3{ -x * y / horizontal, horizontal, -z * y / horizontal },
        Vec3{ -x, -y, -z }
    };
    std::array<float, 16> matrix{};
    for (std::size_t row = 0; row < axes.size(); ++row) {
        const auto& axis = axes[row];
        float extent = 1.0f;
        float offset = 0.0f;
        for (std::size_t col = 0; col < axis.size(); ++col) {
            extent += std::abs(axis[col]) * halfExtents[col];
            offset += axis[col] * center[col];
        }
        for (std::size_t col = 0; col < axis.size(); ++col) {
            matrix[col * 4 + row] = axis[col] / extent;
        }
        matrix[12 + row] = -offset / extent;
    }
    matrix[15] = 1.0f;
    return matrix;
}

// Both the camera background and model reflections sample the same daylight.
inline constexpr auto panoramaShader = R"(
uniform bool solarActive;
uniform sampler2D solarSkyMask;
uniform vec3 sunDirection;
uniform vec3 sunDirect;
uniform vec3 sunAmbient;

vec3 sampleEnvironment(sampler2D source, vec2 uv, bool showDisk) {
    vec3 foreground = texture(source, uv).rgb;
    if (!solarActive) return foreground;

    vec3 mask = texture(solarSkyMask, uv).rgb;
    vec3 sourceColor = foreground;
    if (mask.g > 0.0 && mask.r < 1.0) {
        // Use the nearby unlit water to remove the source panorama's fixed sun glint.
        foreground = mix(foreground, texture(source, uv - vec2(0.10, 0.0)).rgb, mask.g);
    }

    const float skyPi = 3.14159265359;
    float solarElevation = sunDirection.y;
    float twilight = 1.0 - smoothstep(0.08, 0.45, solarElevation);
    foreground *= mix(vec3(1.13, 1.15, 1.17), vec3(0.83, 0.84, 0.90), twilight);
    float skyBlend = max(mask.r, mask.b * 0.36);
    if (skyBlend <= 0.0) return clamp(foreground, 0.0, 1.0);

    float azimuth = uv.x * 2.0 * skyPi;
    float elevation = (0.5 - uv.y) * skyPi;
    vec3 ray = vec3(cos(azimuth) * cos(elevation), sin(elevation), sin(azimuth) * cos(elevation));
    float towardSun = max(0.0, dot(ray, sunDirection));
    float height = pow(clamp(ray.y, 0.0, 1.0), 0.58);
    vec3 zenith = mix(vec3(0.20, 0.45, 0.76), vec3(0.17, 0.28, 0.52), twilight);
    vec3 horizon = mix(vec3(0.69, 0.82, 0.91), vec3(0.68, 0.54, 0.53), twilight);
    vec3 sky = mix(horizon, zenith, height);
    sky += min(sunDirect, vec3(1.0)) * (0.12 * pow(towardSun, 24.0)
        + 0.26 * twilight * pow(towardSun, 6.0) + 0.28 * pow(towardSun, 130.0));
    // Keep high cloud wisps as neutral detail. The source sun and its haze lie below this band.
    float cloud = smoothstep(0.07, 0.29, sourceColor.r - 0.68 * sourceColor.b) * smoothstep(0.08, 0.21, ray.y);
    vec3 cloudColor = mix(vec3(0.87, 0.91, 0.94), vec3(0.69, 0.60, 0.62), twilight);
    sky = mix(sky, cloudColor, cloud * 0.72);
    if (showDisk) {
        sky = mix(sky, sqrt(min(sunDirect * 1.9, vec3(1.0))), smoothstep(0.99990, 0.99997, towardSun));
    }
    return mix(clamp(foreground, 0.0, 1.0), clamp(sky, 0.0, 1.0), skyBlend);
}
)";

} // namespace daylight
