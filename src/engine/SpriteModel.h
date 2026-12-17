// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct WorldModelMesh;

// A piece that flies from its assembled position to a fixed resting pose.
// Lengths are fractions of the model's scale and the floor is at y = 0.
struct SpriteModelFragment {
    std::shared_ptr<const WorldModelMesh> mesh;
    std::array<float, 3> from{};
    std::array<float, 3> to{};
    std::array<float, 3> axis{ 0, 1, 0 }; // Unit length.
    float degrees = 0;
    float arc = 0;
    float seconds = 1;
};

struct SpriteModelSound {
    std::string file;
    int volume = 100;
};

struct SpriteModelWalkSound {
    std::size_t frame = 0;
    std::string file;
    int volume = 100;
};

// Bones that deform a single mesh, so an animation needs no mesh of its own per pose.
struct SpriteModelRig {
    static constexpr std::size_t kMaxBones = 48;
    using Bone = std::array<float, 12>; // Column-major 3x4 matrix from the rest pose to the animated one.

    struct Influence {
        std::array<float, 4> bones{};
        std::array<float, 4> weights{};
    };

    struct Clip {
        double seconds = 1;
        bool loop = true;
        std::vector<std::vector<Bone>> frames; // Evenly spaced. The first and last ones mark both ends of the clip.
    };

    std::size_t boneCount = 0;
    std::vector<Influence> influences; // One per mesh vertex.
    std::unordered_map<std::string, Clip> clips;

    const Clip& clip(const std::string& name) const
    {
        const auto found = clips.find(name);
        return found != clips.end() ? found->second : clips.at("idle");
    }

    // Missing clips fall back to "idle", which the loader requires.
    std::vector<Bone> pose(const std::string& name, double time) const
    {
        const auto& source = clip(name);
        const auto last = source.frames.size() - 1;
        auto phase = (std::max)(0.0, time) / source.seconds;
        phase = source.loop ? phase - std::floor(phase) : (std::min)(phase, 1.0);
        const auto position = phase * static_cast<double>(last);
        const auto frame = (std::min)(static_cast<std::size_t>(position), last);
        auto result = source.frames[frame];
        blend(result, source.frames[(std::min)(frame + 1, last)], static_cast<float>(position - static_cast<double>(frame)));
        return result;
    }

    // An all-zero bone hides its vertices. It switches at once instead of growing or shrinking.
    static void blend(std::vector<Bone>& pose, const std::vector<Bone>& other, float amount) noexcept
    {
        if (amount <= 0.0f) {
            return;
        }
        for (std::size_t bone = 0; bone < pose.size(); ++bone) {
            if (pose[bone] == Bone{} || other[bone] == Bone{}) {
                continue;
            }
            for (std::size_t i = 0; i < pose[bone].size(); ++i) {
                pose[bone][i] += (other[bone][i] - pose[bone][i]) * amount;
            }
        }
    }
};

// Gentle vertical motion of floating models. Lengths are fractions of the model's scale.
struct SpriteModelHover {
    float elevation = 0;
    float amplitude = 0;
    float seconds = 1;
};

// Three-dimensional replacement for a sprite set. OpenGL draws it instead of the
// billboard; the sprite still owns position, visibility, size and game rules.
struct SpriteModel {
    std::shared_ptr<const WorldModelMesh> mesh; // Optional when fragments are present.
    float scale = 1;
    float yawDegrees = 0;
    float growSeconds = 0; // The main mesh rises from the floor over this time.
    bool replacesEffect = false; // As debris, it also replaces the destruction effect sprite.
    std::string debris; // Optional sprite model left behind instead of the one of the destroyed sprite set.
    std::vector<SpriteModelFragment> fragments;
    std::unordered_map<std::string, std::vector<std::shared_ptr<const WorldModelMesh>>> animations;
    std::vector<SpriteModelWalkSound> walkSounds;
    // Variants to choose from for "voice", "alert", "attack", "hurt", and "death".
    std::unordered_map<std::string, std::vector<SpriteModelSound>> sounds;
    std::optional<SpriteModelRig> rig; // Deforms the main mesh and replaces the pose lists.
    std::optional<SpriteModelHover> hover;

    const WorldModelMesh* meshForFrame(const std::string& animation, std::size_t frame) const noexcept
    {
        const auto clip = animations.find(animation);
        if (clip == animations.end() || clip->second.empty()) {
            return mesh.get();
        }
        return clip->second[(std::min)(frame, clip->second.size() - 1)].get();
    }

    // Pose within the model, as a column-major matrix. The motion is a pure function of
    // time, so reloading a level or checkpoint reproduces the settled debris exactly.
    static std::array<float, 16> fragmentTransform(const SpriteModelFragment& fragment, double time) noexcept
    {
        constexpr float kLanding = 0.78f;
        const auto progress = static_cast<float>(std::clamp(time / fragment.seconds, 0.0, 1.0));
        const auto fall = (std::min)(1.0f, progress / kLanding);
        const auto slide = 1 - (1 - progress) * (1 - progress);
        auto height = std::lerp(fragment.from[1], fragment.to[1], fall * fall) + 4 * fragment.arc * fall * (1 - fall);
        if (progress > kLanding) {
            const auto bounce = (progress - kLanding) / (1 - kLanding);
            height += 0.6f * fragment.arc * bounce * (1 - bounce);
        }
        const auto angle = fragment.degrees * slide * std::numbers::pi_v<float> / 180.0f;
        const auto c = std::cos(angle);
        const auto s = std::sin(angle);
        const auto [x, y, z] = fragment.axis;
        const auto k = 1 - c;
        return {
            c + k * x * x, k * x * y + s * z, k * x * z - s * y, 0,
            k * x * y - s * z, c + k * y * y, k * y * z + s * x, 0,
            k * x * z + s * y, k * y * z - s * x, c + k * z * z, 0,
            std::lerp(fragment.from[0], fragment.to[0], slide), height,
            std::lerp(fragment.from[2], fragment.to[2], slide), 1
        };
    }

    float growth(double time) const noexcept
    {
        return growSeconds > 0 ? static_cast<float>(std::clamp(time / growSeconds, 0.0, 1.0)) : 1.0f;
    }
};
