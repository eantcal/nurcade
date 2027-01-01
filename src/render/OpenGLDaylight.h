// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace solar {

using Vec3 = std::array<float, 3>;

struct Sun {
    Vec3 direction;
    Vec3 direct;
    Vec3 ambient;
};

// Sun for a local time of day in hours. 08:00, 12:00 and 18:00 are the original
// morning, noon and sunset presets; other times interpolate between keyframes.
// After twilight the direction is still defined, with only cool ambient light.
inline Sun at(double hours)
{
    constexpr float radians = std::numbers::pi_v<float> / 180.0f;
    struct Key {
        float hour, azimuth, elevation;
        Vec3 direct, ambient;
    };
    // Azimuth keeps increasing through the night so interpolation never wraps backwards.
    constexpr std::array keys{
        Key{ 6, 95, 3, { 0.45f, 0.30f, 0.22f }, { 0.40f, 0.42f, 0.52f } },
        Key{ 8, 130, 23, { 0.79f, 0.66f, 0.51f }, { 0.61f, 0.67f, 0.77f } },
        Key{ 12, 202, 61, { 0.80f, 0.78f, 0.73f }, { 0.69f, 0.75f, 0.83f } },
        Key{ 18, 263, 7, { 1.1f, 0.71f, 0.39f }, { 0.48f, 0.52f, 0.64f } },
        Key{ 20, 280, 3, { 0.20f, 0.14f, 0.14f }, { 0.24f, 0.26f, 0.36f } },
        Key{ 22, 320, 3, {}, { 0.16f, 0.18f, 0.28f } },
        Key{ 28, 420, 3, {}, { 0.16f, 0.18f, 0.28f } },
        Key{ 30, 455, 3, { 0.45f, 0.30f, 0.22f }, { 0.40f, 0.42f, 0.52f } },
    };
    auto hour = static_cast<float>(std::fmod(std::fmod(hours, 24.0) + 24.0, 24.0));
    if (hour < keys.front().hour) {
        hour += 24.0f;
    }
    std::size_t next = 1;
    while (next + 1 < keys.size() && hour > keys[next].hour) {
        ++next;
    }
    const auto& a = keys[next - 1];
    const auto& b = keys[next];
    const float t = (hour - a.hour) / (b.hour - a.hour);
    const auto mix = [t](float x, float y) { return x + (y - x) * t; };
    const auto mix3 = [&](const Vec3& x, const Vec3& y) {
        return Vec3{ mix(x[0], y[0]), mix(x[1], y[1]), mix(x[2], y[2]) };
    };
    const float azimuth = mix(a.azimuth, b.azimuth) * radians;
    const float elevation = mix(a.elevation, b.elevation) * radians;
    const float horizontal = std::cos(elevation);
    return { { horizontal * std::cos(azimuth), std::sin(elevation), horizontal * std::sin(azimuth) },
        mix3(a.direct, b.direct), mix3(a.ambient, b.ambient) };
}

// How far the lamps and windows of a city are on, from 0 by day to 1 at night.
inline float cityLights(const Sun& sun)
{
    const float t = std::clamp((0.50f - sun.ambient[0]) / 0.26f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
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
uniform float cityLights;
uniform sampler2D cloudNoise;
uniform vec4 clouds; // Share of the sky, where the wind has carried them, and their size on the ground. Negative without them.

// On a flat layer above the world, where a place is the direction of a ray divided by its height.
float cloudDensity(vec2 place) {
    vec2 at = place * 0.105 + clouds.yz;
    float field = 0.60 * textureLod(cloudNoise, at, 0.0).r + 0.25 * textureLod(cloudNoise, at * 2.7 + clouds.zy * 0.8, 0.0).g
        + 0.10 * textureLod(cloudNoise, at * 7.1 + clouds.yz * 1.6, 0.0).r + 0.05 * textureLod(cloudNoise, at * 17.3, 0.0).g;
    float edge = 0.5 - 0.66 * (clouds.x - 0.5);
    return smoothstep(edge - 0.03, edge + 0.19, field);
}

vec3 sampleEnvironment(sampler2D source, vec2 uv, bool showDisk) {
    vec3 foreground = texture(source, uv).rgb;
    if (!solarActive) return foreground;

    vec3 mask = texture(solarSkyMask, uv).rgb;
    vec3 sourceColor = foreground;

    const float skyPi = 3.14159265359;
    float solarElevation = sunDirection.y;
    float twilight = 1.0 - smoothstep(0.08, 0.45, solarElevation);
    foreground *= mix(vec3(1.13, 1.15, 1.17), vec3(0.83, 0.84, 0.90), twilight);
    float daylight = smoothstep(0.0, 0.22, sunDirect.r);
    foreground *= mix(vec3(0.16, 0.21, 0.33), mix(vec3(1.0), vec3(0.50, 0.47, 0.58), cityLights), daylight);
    // The green channel holds the lamps and the windows. Most are warm.
    vec2 lamp = floor(uv * vec2(1400.0, 700.0));
    float tint = fract(sin(dot(lamp, vec2(12.9898, 78.233))) * 43758.5453);
    vec3 lights = mask.g * (1.0 - mask.r) * cityLights
        * mix(vec3(1.0, 0.70, 0.36), vec3(0.80, 0.90, 1.0), smoothstep(0.62, 0.85, tint));
    float skyBlend = max(mask.r, mask.b * 0.36);
    if (skyBlend <= 0.0) return clamp(foreground + lights, 0.0, 1.0);

    float azimuth = uv.x * 2.0 * skyPi;
    float elevation = (0.5 - uv.y) * skyPi;
    vec3 ray = vec3(cos(azimuth) * cos(elevation), sin(elevation), sin(azimuth) * cos(elevation));
    float towardSun = max(0.0, dot(ray, sunDirection));
    float height = pow(clamp(ray.y, 0.0, 1.0), 0.58);
    vec3 zenith = mix(vec3(0.20, 0.45, 0.76), vec3(0.17, 0.28, 0.52), twilight);
    vec3 horizon = mix(vec3(0.69, 0.82, 0.91), vec3(0.68, 0.54, 0.53), twilight);
    // At dusk only the side of the sun still glows.
    float afterglow = smoothstep(-0.5, 1.0, dot(normalize(ray.xz + vec2(1.0e-5)), normalize(sunDirection.xz)));
    zenith = mix(zenith, vec3(0.075, 0.115, 0.27), cityLights);
    horizon = mix(horizon, mix(vec3(0.27, 0.25, 0.38), vec3(0.80, 0.42, 0.27), afterglow * afterglow), cityLights);
    vec3 sky = mix(horizon, zenith, height);
    sky += min(sunDirect, vec3(1.0)) * (0.12 * pow(towardSun, 24.0)
        + 0.26 * twilight * pow(towardSun, 6.0) + 0.28 * pow(towardSun, 130.0));
    // Keep high cloud wisps as neutral detail. The source sun and its haze lie below this band.
    float cloud = clouds.x >= 0.0 ? 0.0 : smoothstep(0.07, 0.29, sourceColor.r - 0.68 * sourceColor.b) * smoothstep(0.08, 0.21, ray.y);
    vec3 cloudColor = mix(vec3(0.87, 0.91, 0.94), vec3(0.69, 0.60, 0.62), twilight);
    sky = mix(sky, cloudColor * mix(1.0, 0.55, cityLights), cloud * 0.72);
    vec3 nightSky = mix(vec3(0.11, 0.15, 0.25), vec3(0.025, 0.042, 0.09), height);
    sky = mix(nightSky, sky, daylight);
    if (showDisk) {
        sky = mix(sky, sqrt(min(sunDirect * 1.9, vec3(1.0))),
            daylight * smoothstep(0.99990, 0.99997, towardSun));
    }
    if (clouds.x >= 0.0 && ray.y > 0.0) {
        vec2 place = ray.xz / (ray.y + 0.12);
        float density = cloudDensity(place);
        if (density > 0.0) {
            // What lies between a part of the cloud and the sun darkens it.
            float shade = density * 0.5;
            if (showDisk) {
                vec2 sunward = normalize(sunDirection.xz + vec2(1.0e-5)) * (0.25 + 0.35 * (1.0 - sunDirection.y));
                shade = 0.5 * cloudDensity(place + sunward * 0.5) + 0.5 * cloudDensity(place + sunward);
            }
            vec3 bright = mix(vec3(0.97, 0.97, 0.96), vec3(0.98, 0.74, 0.60), twilight);
            vec3 dark = mix(vec3(0.50, 0.55, 0.62), vec3(0.40, 0.34, 0.42), twilight);
            bright = mix(bright, vec3(0.52, 0.40, 0.45), cityLights);
            dark = mix(dark, vec3(0.16, 0.16, 0.24), cityLights);
            vec3 body = mix(bright, dark, smoothstep(0.05, 1.0, shade) * (0.55 + 0.45 * clouds.x) * smoothstep(0.0, 0.7, density));
            // Folds: the side toward the sun is brighter. They keep an overcast sky from being one flat color.
            vec2 fold = place * 0.34 + clouds.zy * 1.7;
            vec2 lean = showDisk ? normalize(sunDirection.xz + vec2(1.0e-5)) * 0.035 : vec2(0.025);
            float relief = 0.65 * (textureLod(cloudNoise, fold, 0.0).r - textureLod(cloudNoise, fold + lean, 0.0).r)
                + 0.35 * (textureLod(cloudNoise, fold * 2.9, 0.0).g - textureLod(cloudNoise, fold * 2.9 + lean, 0.0).g);
            float lump = textureLod(cloudNoise, fold * 0.8 + 0.37, 0.0).g - 0.5;
            body *= clamp(1.0 + density * (0.34 * lump - 0.60 * relief), 0.70, 1.30);
            body += min(sunDirect, vec3(1.0)) * 0.30 * pow(towardSun, 40.0) * (1.0 - density);
            body = mix(vec3(0.055, 0.070, 0.115), body, daylight);
            sky = mix(sky, body, smoothstep(0.0, 0.75, density) * smoothstep(0.015, 0.16, ray.y) * 0.96);
        }
    }
    return clamp(mix(clamp(foreground, 0.0, 1.0), clamp(sky, 0.0, 1.0), skyBlend) + lights, 0.0, 1.0);
}
)";

} // namespace solar
