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
    static constexpr std::size_t kMaxBones = 50;
    using Bone = std::array<float, 12>; // Column-major 3x4 matrix from the rest pose to the animated one.

    struct Influence {
        std::array<float, 4> bones{};
        std::array<float, 4> weights{};
    };

    struct Clip {
        double seconds = 1;
        bool loop = true;
        std::vector<std::vector<Bone>> frames; // Evenly spaced. The first and last ones mark both ends of the clip.
        double speed = 0; // Walking speed, in model units per second, at which the feet do not slide. Zero if unknown.
        double meleeImpactSeconds = 0; // Optional contact time in a single non-looping attack.
    };

    // Part of the body that can turn on its own, such as the torso over the hips.
    struct Joint {
        std::size_t root = 0; // Bone that carries the pivot.
        std::array<float, 3> pivot{}; // In the rest pose.
        std::vector<std::size_t> bones; // All those that turn.
    };

    std::size_t boneCount = 0;
    std::vector<Influence> influences; // One per mesh vertex.
    std::unordered_map<std::string, Clip> clips;
    std::optional<Joint> torso;
    std::optional<Joint> head;
    std::vector<std::size_t> weapon; // Bones that disappear when the player takes the weapon from the body.
    std::array<float, 3> flashColor{ 1.0f, 0.66f, 0.32f }; // Light of the muzzle flash.
    bool machine = false; // Damage leaves soot instead of blood.
    std::vector<float> occlusion; // Ambient light that reaches each vertex, or empty.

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
        // A looping clip plays backwards when its time runs below zero.
        auto phase = (source.loop ? time : (std::max)(0.0, time)) / source.seconds;
        phase = source.loop ? phase - std::floor(phase) : (std::min)(phase, 1.0);
        const auto position = phase * static_cast<double>(last);
        const auto frame = (std::min)(static_cast<std::size_t>(position), last);
        auto result = source.frames[frame];
        blend(result, source.frames[(std::min)(frame + 1, last)], static_cast<float>(position - static_cast<double>(frame)));
        return result;
    }

    static std::array<float, 3> transform(const Bone& bone, const std::array<float, 3>& point) noexcept
    {
        std::array<float, 3> result{};
        for (std::size_t row = 0; row < 3; ++row) {
            result[row] = bone[row] * point[0] + bone[3 + row] * point[1] + bone[6 + row] * point[2] + bone[9 + row];
        }
        return result;
    }

    // Rotates a joint about its pivot. Yaw turns like the sprite's facing angle, pitch leans forward
    // and roll leans toward +X, in radians.
    static void turn(std::vector<Bone>& pose, const Joint& joint, float yaw, float pitch, float roll) noexcept
    {
        const auto center = transform(pose[joint.root], joint.pivot);
        const auto cy = std::cos(yaw), sy = std::sin(yaw);
        const auto cp = std::cos(pitch), sp = std::sin(pitch);
        const auto cr = std::cos(roll), sr = std::sin(roll);
        for (const auto index : joint.bones) {
            auto& bone = pose[index];
            if (bone == Bone{}) {
                continue;
            }
            for (std::size_t column = 0; column < 4; ++column) {
                auto* v = &bone[column * 3];
                const auto offset = [&](std::size_t axis) { return column == 3 ? center[axis] : 0.0f; };
                const auto x = v[0] - offset(0), y = v[1] - offset(1), z = v[2] - offset(2);
                const auto x1 = cr * x + sr * y, y1 = cr * y - sr * x;
                const auto y2 = cp * y1 - sp * z, z2 = sp * y1 + cp * z;
                v[0] = cy * x1 - sy * z2 + offset(0);
                v[1] = y2 + offset(1);
                v[2] = sy * x1 + cy * z2 + offset(2);
            }
        }
    }

    // Keeps the torso of a pose and takes the hips and legs of another one.
    static void replaceLegs(std::vector<Bone>& pose, const std::vector<Bone>& legs, const Joint& torso, float amount) noexcept
    {
        const auto before = transform(pose[torso.root], torso.pivot);
        auto mixed = pose;
        blend(mixed, legs, amount);
        const auto after = transform(mixed[torso.root], torso.pivot);
        for (const auto index : torso.bones) {
            mixed[index] = pose[index];
            if (pose[index] != Bone{}) {
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    mixed[index][9 + axis] += after[axis] - before[axis];
                }
            }
        }
        pose = std::move(mixed);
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
    float turnSeconds = 0; // One turn around itself. Zero stands still.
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
    // Variants to choose from for "voice", "alert", "attack", "hurt", "death", and "open", for a portal.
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
