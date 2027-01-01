// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <numeric>
#include <vector>

// What fills the air: fire, smoke, steam, sparks, beams of light and clouds.
namespace air {

using Vec3 = std::array<float, 3>;

enum class Kind { Puff, Glow, Spark };

struct Particle {
    Kind kind = Kind::Puff;
    Vec3 at{};
    float radius = 0.0f;
    Vec3 color{}; // Of the smoke before the light of the place, or of the light itself.
    float alpha = 1.0f;
    float heat = 0.0f; // From smoke, zero, to white fire.
    float seed = 0.0f;
    Vec3 stretch{}; // Half the length of a spark.
};

struct Vertex {
    Vec3 at;
    std::array<float, 2> uv;
    std::array<float, 4> color;
    std::array<float, 4> look; // Kind, heat, seed and the distance over which it fades at a surface.
};

// The same numbers for the same effect in every picture.
class Chance {
public:
    explicit Chance(std::uint32_t seed) noexcept : m_state(seed * 2654435761u + 977u) {}

    float operator()(float low = 0.0f, float high = 1.0f) noexcept
    {
        m_state ^= m_state << 13;
        m_state ^= m_state >> 17;
        m_state ^= m_state << 5;
        return low + (high - low) * static_cast<float>(m_state >> 8) / 16777216.0f;
    }

private:
    std::uint32_t m_state;
};

inline float smooth(float from, float to, float value) noexcept
{
    const auto t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Fire that turns into smoke, sparks that fall and dust along the floor. Size is the radius of the fire.
// The smoke is gone at the end, in seconds.
inline void addBlast(std::vector<Particle>& list, const Vec3& at, float size, float cell, float ground, float top,
    float seconds, float end)
{
    Chance chance(static_cast<std::uint32_t>(std::abs(at[0] * 7.0f + at[1] * 3.0f + at[2] * 11.0f)) + 1u);
    const auto inside = [&](Vec3 p, float radius) {
        p[1] = std::clamp(p[1], ground + radius * 0.35f, std::max(ground + radius * 0.35f, top - radius * 0.25f));
        return p;
    };
    if (seconds < 0.22f) {
        const auto left = 1.0f - seconds / 0.22f;
        list.push_back({ Kind::Glow, at, size * 2.6f, { 1.0f, 0.74f, 0.42f }, 1.5f * left * left });
    }
    constexpr int fires = 20;
    for (int i = 0; i < fires; ++i) {
        const auto turn = chance(0.0f, 2.0f * std::numbers::pi_v<float>), climb = chance(-0.35f, 1.0f);
        const auto flat = std::sqrt(std::max(0.0f, 1.0f - climb * climb));
        const auto reach = size * chance(0.25f, 1.0f), wide = size * chance(0.30f, 0.52f), seed = chance(0.0f, 64.0f);
        const auto burns = chance(0.50f, 1.25f), last = std::min(end, chance(0.45f, 1.0f) * end), rises = cell * chance(0.10f, 0.26f);
        if (seconds >= last) {
            continue;
        }
        const auto out = reach * (1.0f - std::exp(-6.5f * seconds));
        const auto radius = wide * (0.35f + 0.65f * (1.0f - std::exp(-9.0f * seconds)) + 0.34f * seconds);
        const auto lift = rises * seconds;
        const auto heat = std::max(0.0f, 1.05f - seconds / burns);
        const auto fade = smooth(0.0f, 0.03f, seconds) * (1.0f - smooth(0.25f * last, last, seconds));
        const auto soot = chance(0.24f, 0.44f);
        list.push_back({ Kind::Puff, inside({ at[0] + out * flat * std::cos(turn), at[1] + out * climb * 0.8f + lift, at[2] + out * flat * std::sin(turn) }, radius),
            radius, { soot, soot * 0.96f, soot * 0.92f }, 0.85f * fade, heat, seed });
    }
    constexpr int sparks = 46;
    for (int i = 0; i < sparks; ++i) {
        const auto turn = chance(0.0f, 2.0f * std::numbers::pi_v<float>), climb = chance(-0.1f, 1.0f);
        const auto flat = std::sqrt(std::max(0.0f, 1.0f - climb * climb));
        const auto speed = (cell + size) * chance(1.2f, 4.2f), last = chance(0.35f, 1.35f), thick = cell * chance(0.006f, 0.014f);
        if (seconds >= last) {
            continue;
        }
        constexpr float drag = 1.9f;
        const auto slow = std::exp(-drag * seconds), gone = (1.0f - slow) / drag, fall = 2.6f * cell;
        const Vec3 pace{ speed * flat * std::cos(turn) * slow, speed * climb * slow - 2.0f * fall * seconds, speed * flat * std::sin(turn) * slow };
        const Vec3 place{ at[0] + speed * flat * std::cos(turn) * gone, at[1] + speed * climb * gone - fall * seconds * seconds,
            at[2] + speed * flat * std::sin(turn) * gone };
        if (place[1] < ground || place[1] > top) {
            continue;
        }
        const auto left = 1.0f - seconds / last;
        list.push_back({ Kind::Spark, place, thick, { 1.0f, 0.42f + 0.45f * left, 0.10f + 0.40f * left * left }, 1.6f * left, 0.0f, 0.0f,
            { pace[0] * 0.014f, pace[1] * 0.014f, pace[2] * 0.014f } });
    }
    if (at[1] - ground > 1.1f * cell) {
        return; // In the air.
    }
    constexpr int rings = 16;
    for (int i = 0; i < rings; ++i) {
        const auto turn = (static_cast<float>(i) + chance()) * 2.0f * std::numbers::pi_v<float> / rings;
        const auto reach = size * chance(1.3f, 2.2f), last = std::min(end, chance(1.0f, 2.0f)), seed = chance(0.0f, 64.0f);
        if (seconds >= last) {
            continue;
        }
        const auto out = reach * (1.0f - std::exp(-3.6f * seconds)), radius = size * (0.16f + 0.26f * std::sqrt(seconds));
        const auto fade = smooth(0.0f, 0.08f, seconds) * (1.0f - smooth(0.2f * last, last, seconds));
        list.push_back({ Kind::Puff, { at[0] + out * std::cos(turn), ground + radius * 0.55f, at[2] + out * std::sin(turn) }, radius,
            { 0.46f, 0.42f, 0.37f }, 0.42f * fade, 0.0f, seed });
    }
}

// Puffs that are born at the source, grow, and vanish at the top.
inline void addVapor(std::vector<Particle>& list, const WorldVapor& vapor, std::size_t index, double time)
{
    const auto own = static_cast<double>(index) * 0.381;
    const auto life = static_cast<double>(vapor.seconds);
    const int count = std::clamp(static_cast<int>(vapor.rise / (0.45f * (vapor.width + vapor.spread) * 0.5f)) + 3, 5, 14);
    for (int i = 0; i < count; ++i) {
        const auto turns = time / life + own + static_cast<double>(i) / count;
        const auto age = static_cast<float>(turns - std::floor(turns));
        Chance chance(static_cast<std::uint32_t>(std::fmod(std::floor(turns), 4096.0)) * 31u + static_cast<std::uint32_t>(i) * 7u
            + static_cast<std::uint32_t>(index) * 1013u);
        auto strength = 1.0f;
        if (vapor.every > 0.0f) {
            // It comes in jets. A puff keeps the strength of the moment when it left.
            const auto born = (time - age * life) / vapor.every + own * 3.7;
            strength = smooth(0.0f, 0.06f, static_cast<float>(born - std::floor(born)))
                * (1.0f - smooth(0.28f, 0.45f, static_cast<float>(born - std::floor(born))));
        }
        const auto alpha = vapor.density * strength * smooth(0.0f, 0.12f, age) * (1.0f - smooth(0.35f, 1.0f, age));
        if (alpha < 0.004f) {
            continue;
        }
        const auto turn = chance(0.0f, 2.0f * std::numbers::pi_v<float>), aside = 0.35f * chance() * vapor.width;
        const auto radius = 0.5f * std::lerp(vapor.width, vapor.spread, std::sqrt(age)) * chance(0.85f, 1.2f);
        const auto sway = 0.18f * vapor.spread * age * std::sin(static_cast<float>(std::fmod(time * 0.7 + own * 9.0, 2.0 * std::numbers::pi)) + 4.0f * age);
        const auto climb = vapor.rise * (1.0f - (1.0f - age) * (1.0f - 0.55f * age));
        list.push_back({ Kind::Puff, { vapor.at[0] + vapor.toward[0] * climb + aside * std::cos(turn) + sway + vapor.drift[0] * age * age,
                                        vapor.at[1] + vapor.toward[1] * climb,
                                        vapor.at[2] + vapor.toward[2] * climb + aside * std::sin(turn) + 0.6f * sway + vapor.drift[1] * age * age },
            radius, vapor.color, alpha, 0.0f, chance(0.0f, 64.0f) });
    }
}

// Where a beam points now, and how bright it is.
struct BeamNow {
    Vec3 toward{};
    float strength = 1.0f;
};

inline BeamNow beamAt(const WorldBeam& beam, double time)
{
    auto yaw = static_cast<double>(beam.yaw);
    if (beam.sweepSeconds > 0.0f) {
        const auto turns = time / beam.sweepSeconds;
        yaw += beam.sweep >= 2.0f * std::numbers::pi_v<float> ? 2.0 * std::numbers::pi * (turns - std::floor(turns))
            : 0.5 * beam.sweep * std::sin(2.0 * std::numbers::pi * (turns - std::floor(turns)));
    }
    BeamNow now{ { static_cast<float>(std::cos(yaw) * std::cos(beam.pitch)), std::sin(beam.pitch), static_cast<float>(std::sin(yaw) * std::cos(beam.pitch)) } };
    if (beam.faulty) {
        // A bad contact: mostly on, at times it trembles or goes out.
        const auto slot = std::floor(time * 14.0), spell = std::floor(time / 2.3);
        Chance chance(static_cast<std::uint32_t>(std::fmod(slot, 65536.0)) + static_cast<std::uint32_t>(beam.at[0] + beam.at[2]));
        Chance mood(static_cast<std::uint32_t>(std::fmod(spell, 65536.0)) * 17u + static_cast<std::uint32_t>(beam.at[0]));
        now.strength = mood() < 0.45f ? chance(0.05f, 1.0f) : 0.94f + chance(0.0f, 0.06f);
    }
    return now;
}

// The share of the sky that is covered. It goes from few clouds to many and back.
inline float cloudCover(const WorldClouds& clouds, double time)
{
    if (clouds.seconds <= 0.0f) {
        return clouds.most;
    }
    const auto turns = time / clouds.seconds + 0.20;
    const auto wave = 0.5f - 0.5f * static_cast<float>(std::cos(2.0 * std::numbers::pi * (turns - std::floor(turns))));
    return std::lerp(clouds.least, clouds.most, smooth(0.0f, 1.0f, wave));
}

constexpr int kNoiseSize = 256;

// Two soft patterns that repeat without a seam. Every value is equally common, so a limit is also a share.
inline std::vector<std::uint16_t> makeNoise()
{
    constexpr auto count = static_cast<std::size_t>(kNoiseSize) * kNoiseSize;
    std::vector<std::uint16_t> result(count * 2);
    std::vector<float> field(count);
    std::vector<std::uint32_t> order(count);
    for (std::size_t channel = 0; channel < 2; ++channel) {
        std::fill(field.begin(), field.end(), 0.0f);
        auto weight = 1.0f;
        for (int period = 4; period <= 128; period *= 2, weight *= 0.52f) {
            std::vector<std::array<float, 2>> slopes(static_cast<std::size_t>(period) * period);
            Chance chance(static_cast<std::uint32_t>(period) * 13u + static_cast<std::uint32_t>(channel) * 101u);
            for (auto& slope : slopes) {
                const auto angle = chance(0.0f, 2.0f * std::numbers::pi_v<float>);
                slope = { std::cos(angle), std::sin(angle) };
            }
            for (int y = 0; y < kNoiseSize; ++y) {
                for (int x = 0; x < kNoiseSize; ++x) {
                    const auto u = static_cast<float>(x * period) / kNoiseSize, v = static_cast<float>(y * period) / kNoiseSize;
                    const int left = static_cast<int>(u), low = static_cast<int>(v);
                    const auto fu = u - static_cast<float>(left), fv = v - static_cast<float>(low);
                    const auto at = [&](int i, int j) {
                        const auto& slope = slopes[static_cast<std::size_t>(((low + j) % period) * period + (left + i) % period)];
                        return slope[0] * (fu - static_cast<float>(i)) + slope[1] * (fv - static_cast<float>(j));
                    };
                    const auto ease = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
                    field[static_cast<std::size_t>(y * kNoiseSize + x)] += weight
                        * std::lerp(std::lerp(at(0, 0), at(1, 0), ease(fu)), std::lerp(at(0, 1), at(1, 1), ease(fu)), ease(fv));
                }
            }
        }
        std::iota(order.begin(), order.end(), 0u);
        std::sort(order.begin(), order.end(), [&](auto a, auto b) { return field[a] < field[b]; });
        for (std::size_t rank = 0; rank < count; ++rank) {
            result[order[rank] * 2 + channel] = static_cast<std::uint16_t>(rank * 65535 / (count - 1));
        }
    }
    return result;
}

inline constexpr auto particleVertexShader = R"(#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 corner;
layout(location = 2) in vec4 tint;
layout(location = 3) in vec4 look;
uniform mat4 worldToClip;
out vec2 uv;
out vec4 light;
flat out vec4 kind;
void main() {
    gl_Position = worldToClip * vec4(position, 1.0);
    uv = corner;
    light = tint;
    kind = look;
}
)";

// The colour is already multiplied by its opacity, so that light adds and smoke covers.
inline constexpr auto particleFragmentShader = R"(#version 330 core
in vec2 uv;
in vec4 light;
flat in vec4 kind;
uniform sampler2D depthMap;
uniform sampler2D noiseMap;
uniform vec2 depthRange; // Near and far planes.
uniform vec2 nearFade; // Nothing may hide the whole picture.
uniform vec4 haze;
uniform vec2 hazeReach;
out vec4 color;

void main() {
    float z = texelFetch(depthMap, ivec2(gl_FragCoord.xy), 0).r * 2.0 - 1.0;
    float behind = 2.0 * depthRange.x * depthRange.y / (depthRange.y + depthRange.x - z * (depthRange.y - depthRange.x));
    float away = 1.0 / gl_FragCoord.w;
    float seen = clamp((behind - away) / kind.w, 0.0, 1.0) * smoothstep(nearFade.x, nearFade.y, away);
    if (seen <= 0.0) discard;
    float middle = length(uv);
    if (kind.x > 1.5) {
        float line = smoothstep(1.0, 0.0, abs(uv.x)) * smoothstep(1.0, 0.1, abs(uv.y));
        color = vec4(light.rgb * light.a * line * seen, 0.0);
        return;
    }
    if (kind.x > 0.5) {
        float glow = max(0.0, 1.0 - middle);
        color = vec4(light.rgb * light.a * glow * glow * (0.5 + 0.5 * glow) * seen, 0.0);
        return;
    }
    if (middle >= 1.0) discard;
    vec2 place = vec2(kind.z * 0.617, kind.z * 0.253);
    float turn = kind.z * 2.4;
    vec2 turned = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * uv;
    float coarse = texture(noiseMap, uv * 0.17 + place).r;
    float fine = texture(noiseMap, turned * 0.43 - place.yx).g;
    float grain = 0.60 * coarse + 0.40 * fine;
    float cover = smoothstep(1.0, 0.18, middle + (grain - 0.5) * 0.85) * smoothstep(1.0, 0.80, middle) * light.a * seen;
    // Lit from above: the sides of the folds that look up are brighter.
    float above = texture(noiseMap, (uv + vec2(0.10, 0.22)) * 0.17 + place).r;
    float shade = clamp(0.86 + 1.1 * (coarse - above) + 0.20 * uv.y, 0.40, 1.45);
    float heat = clamp(kind.y * 1.55 - middle * 0.55 + (grain - 0.5) * 1.5 * smoothstep(0.0, 0.25, kind.y), 0.0, 1.0) * step(0.001, kind.y);
    vec3 fire = mix(vec3(0.55, 0.07, 0.01), vec3(1.25, 0.46, 0.07), smoothstep(0.08, 0.50, heat));
    fire = mix(fire, vec3(1.55, 1.22, 0.74), smoothstep(0.50, 0.98, heat));
    float burning = smoothstep(0.02, 0.35, heat);
    vec3 body = mix(light.rgb * shade, fire, burning);
    float thick = haze.a * (1.0 - exp(-2.5 * max(0.0, away - hazeReach.x) / max(1.0, hazeReach.y - hazeReach.x)));
    body = mix(body, haze.rgb, thick);
    color = vec4(body * cover, cover * (1.0 - 0.45 * burning));
}
)";

constexpr std::size_t kMaxBeams = 8;

// Half the size of the picture. The sun through the windows and the beams of lamps, seen on the dust of the air.
inline constexpr auto lightFragmentShader = R"(
uniform sampler2D depthMap;
uniform sampler2D noiseMap;
uniform sampler2DShadow solarShadowDepth;
uniform vec2 depthRange;
uniform vec3 lens; // Horizontal and vertical focal lengths and the horizon.
uniform vec3 roll; // Cosine, sine, and width over height.
uniform vec3 eye;
uniform vec3 rightward;
uniform vec3 upward;
uniform vec3 ahead;
uniform float cell;
uniform float time;
uniform vec4 sunColor; // And the strength of its rays. Zero without them.
uniform vec3 sunToward;
uniform mat4 solarToClip;
uniform int beamCount;
uniform vec4 beamFrom[MAX_BEAMS]; // And its length.
uniform vec4 beamToward[MAX_BEAMS]; // And the tangent of half its angle.
uniform vec4 beamColor[MAX_BEAMS]; // And its radius at the lamp.
uniform vec2 beamShadow[MAX_BEAMS]; // Its shadow map, or below zero, and the distance that the map covers.
uniform sampler2DArrayShadow pointShadowMaps;
uniform float pointShadowScale;
out vec4 result; // The light and the distance.

float dust(vec3 p) {
    vec2 drift = vec2(time * 0.006, time * 0.004);
    return 0.45 + 1.1 * texture(noiseMap, vec2(p.x + 0.7 * p.y, p.z - 0.6 * p.y) / cell * 0.13 + drift).r;
}

// One where the lamp reaches the air, and zero behind a wall. The faces are those of the shadows on the surfaces.
float lampReaches(vec2 map, vec3 d) {
    vec3 size = abs(d);
    int face;
    vec3 projected;
    if (size.x >= size.y && size.x >= size.z) {
        face = d.x > 0.0 ? 0 : 1;
        projected = vec3(d.x > 0.0 ? -d.z : d.z, -d.y, size.x);
    } else if (size.y >= size.z) {
        face = d.y > 0.0 ? 2 : 3;
        projected = vec3(d.x, d.y > 0.0 ? d.z : -d.z, size.y);
    } else {
        face = d.z > 0.0 ? 4 : 5;
        projected = vec3(d.z > 0.0 ? d.x : -d.x, -d.y, size.z);
    }
    vec2 uv = projected.xy / max(projected.z, 1.0e-4) * pointShadowScale * 0.5 + 0.5;
    return texture(pointShadowMaps, vec4(uv, map.x * 6.0 + float(face), length(d) / map.y));
}

void main() {
    vec2 size = vec2(textureSize(depthMap, 0));
    ivec2 pixel = min(ivec2(gl_FragCoord.xy) * 2, ivec2(size) - 1);
    float z = texelFetch(depthMap, pixel, 0).r * 2.0 - 1.0;
    float behind = 2.0 * depthRange.x * depthRange.y / (depthRange.y + depthRange.x - z * (depthRange.y - depthRange.x));
    vec2 screen = (vec2(pixel) + 0.5) / size * 2.0 - 1.0;
    vec2 wide = vec2(screen.x * roll.z, screen.y);
    screen = vec2((roll.x * wide.x + roll.y * wide.y) / roll.z, roll.x * wide.y - roll.y * wide.x);
    // A unit along this is a unit of distance along the view.
    vec3 way = ahead + rightward * (screen.x / lens.x) + upward * ((screen.y - lens.z) / lens.y);
    float stretch = length(way);
    vec3 toward = way / stretch;
    float end = behind * stretch;
    // A different start for each pixel of a 4x4 tile. The final pass averages one tile.
    ivec2 tile = ivec2(gl_FragCoord.xy) & 3;
    float start = (float((tile.x * 5 + tile.y * 3 + (tile.x ^ tile.y) * 7) & 15) + 0.5) / 16.0;
    vec3 light = vec3(0.0);

    if (sunColor.a > 0.0) {
        float reach = min(end, 11.0 * cell);
        const int steps = 22;
        float sum = 0.0;
        for (int i = 0; i < steps; ++i) {
            vec3 p = eye + toward * reach * (float(i) + start) / float(steps);
            vec3 projected = (solarToClip * vec4(p, 1.0)).xyz * 0.5 + 0.5;
            if (any(lessThan(projected, vec3(0.0))) || any(greaterThan(projected, vec3(1.0)))) continue;
            sum += texture(solarShadowDepth, vec3(projected.xy, projected.z - 0.0006)) * dust(p);
        }
        float facing = max(0.0, dot(toward, sunToward));
        float glow = sunColor.a * sum / float(steps) * (reach / cell) * (0.07 + 0.13 * facing * facing * facing * facing);
        light += sunColor.rgb * 0.7 * (1.0 - exp(-1.5 * glow)); // Never a white wall, even against the sun.
    }

    for (int i = 0; i < beamCount; ++i) {
        vec3 from = beamFrom[i].xyz - eye;
        vec3 along = beamToward[i].xyz;
        float far = beamFrom[i].w, rim = beamColor[i].w, last = rim + far * beamToward[i].w;
        // The part of the view inside the cylinder around the cone.
        float turn = dot(toward, along), offset = dot(from, along);
        vec3 across = toward - along * turn, gap = from - along * offset;
        float a = dot(across, across), b = dot(across, gap), c = dot(gap, gap) - last * last;
        float near = 0.0, stop = end;
        if (a > 1.0e-6) {
            float root = b * b - a * c;
            if (root <= 0.0) continue;
            root = sqrt(root);
            near = max(near, (b - root) / a);
            stop = min(stop, (b + root) / a);
        } else if (c > 0.0) {
            continue;
        }
        if (abs(turn) > 1.0e-4) {
            float one = offset / turn, two = (offset + far) / turn;
            near = max(near, min(one, two));
            stop = min(stop, max(one, two));
        } else if (-offset < 0.0 || -offset > far) {
            continue;
        }
        if (stop <= near) continue;
        const int steps = 14;
        float stride = (stop - near) / float(steps), sum = 0.0;
        for (int k = 0; k < steps; ++k) {
            vec3 q = toward * (near + stride * (float(k) + start));
            float h = dot(q - from, along);
            float radius = rim + max(h, 0.0) * beamToward[i].w;
            float aside = length(q - from - along * h) / radius;
            float fade = 1.0 - h / far;
            float here = exp(-2.4 * aside * aside) * smoothstep(1.35, 0.7, aside) * fade / (radius / cell + 0.10);
            if (here > 0.0 && beamShadow[i].x >= 0.0) here *= lampReaches(beamShadow[i], q - from);
            sum += here * dust(q + eye);
        }
        light += beamColor[i].rgb * sum * stride / cell * 1.3;
    }
    result = vec4(min(light, vec3(4.0)), behind);
}
)";

} // namespace air
