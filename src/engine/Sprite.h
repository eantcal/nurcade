// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "Color.h"
#include "MapCell.h"
#include "SpriteModel.h"
#include "SpriteMotion.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct SpriteFrame {
    MapCell::TextureResourceKey textureKey = 0;
};

class DirectionalSpriteFrames {
public:
    explicit DirectionalSpriteFrames(std::vector<SpriteFrame> views = {})
        : m_views(std::move(views))
    {
    }

    bool empty() const noexcept
    {
        return m_views.empty();
    }

    size_t viewCount() const noexcept
    {
        return m_views.size();
    }

    const SpriteFrame* frameForView(size_t viewIndex) const noexcept
    {
        if (m_views.empty()) {
            return nullptr;
        }

        return &m_views[viewIndex % m_views.size()];
    }

    size_t selectViewIndex(double cameraX,
        double cameraY,
        double spriteX,
        double spriteY,
        double spriteFacingRadians) const noexcept
    {
        if (m_views.empty()) {
            return 0;
        }

        const auto toCamera =
            std::atan2(cameraY - spriteY, cameraX - spriteX);
        const auto relative = normalizeRadians(toCamera - spriteFacingRadians);
        const auto normalized = relative / twoPi();
        const auto rawIndex = static_cast<size_t>(
            std::floor(normalized * m_views.size() + 0.5));

        return rawIndex % m_views.size();
    }

private:
    static constexpr double pi() noexcept
    {
        return 3.14159265358979323846;
    }

    static constexpr double twoPi() noexcept
    {
        return pi() * 2.0;
    }

    static double normalizeRadians(double angle) noexcept
    {
        while (angle < 0.0) {
            angle += twoPi();
        }

        while (angle >= twoPi()) {
            angle -= twoPi();
        }

        return angle;
    }

    std::vector<SpriteFrame> m_views;
};

struct SpriteAnimationClip {
    SpriteAnimationClip() = default;

    SpriteAnimationClip(
        std::string clipName,
        DirectionalSpriteFrames clipFrames,
        std::vector<DirectionalSpriteFrames> clipFrameSets,
        double clipFrameDurationMs,
        bool clipLoop)
        : name(std::move(clipName)),
          frames(std::move(clipFrames)),
          frameSets(std::move(clipFrameSets)),
          frameDurationMs(clipFrameDurationMs),
          loop(clipLoop)
    {
    }

    std::string name;
    DirectionalSpriteFrames frames;
    std::vector<DirectionalSpriteFrames> frameSets;
    double frameDurationMs = 0.0;
    bool loop = true;
};

struct Sprite {
    double x = 0.0;
    double y = 0.0;
    double facingRadians = 0.0;
    double scale = 1.0;
    double growth = 1.0; // Drawn share of the size, while it comes out of a portal.
    double collisionRadius = 0.0;
    bool visible = true;
    bool blast = false; // The picture of an explosion. OpenGL draws real fire instead.
    Color transparentColor = makeColor(0, 0, 0);
    DirectionalSpriteFrames frames;
    std::vector<SpriteAnimationClip> animations;
    std::string activeAnimation = "idle";
    double animationTimeSeconds = 0.0;
    size_t animationFrameIndex = 0;
    double verticalOffset = 0.0;
    bool followsGround = false;
    bool stepsOver = false; // A solid body so low that the player walks over it.
    bool solidBody = false; // Live actors and physical props only. Pickups remain walkable.
    std::shared_ptr<const SpriteModel> model; // OpenGL draws this instead of the billboard.
    double modelTimeSeconds = std::numeric_limits<double>::infinity(); // Debris is settled by default.
    bool weaponTaken = false; // The player has the weapon that this body carried.
    double modelClockSeconds = 0.0; // Unlike the animation time, it keeps running when the animation changes.
    std::optional<double> modelFacingRadians; // Follows facingRadians gradually once the actor moves.
    SpriteMotion motion;
    std::optional<double> lookRadians; // Where the head turns. Otherwise it faces forward.
    double idleOffsetSeconds = 0.0; // Keeps identical models from breathing in step.
    double thrust = 0.0; // How hard the jets of a floating machine push, up to one. OpenGL shows their light.
    double injury = 0.0; // Lost share of the health. OpenGL shows it as wounds.
    std::string previousAnimation; // Rigged models blend out of it. Empty when there is nothing to blend.
    double previousAnimationTimeSeconds = 0.0;

    const SpriteAnimationClip* animation(const std::string& name) const noexcept
    {
        for (const auto& clip : animations) {
            if (clip.name == name) {
                return &clip;
            }
        }

        return nullptr;
    }

    bool setAnimation(const std::string& name) noexcept
    {
        if (!animation(name)) {
            return false;
        }

        if (activeAnimation != name) {
            if (activeAnimation == "walk") {
                motion.walkSeconds = motion.backwards ? -animationTimeSeconds : animationTimeSeconds;
            }
            previousAnimation = std::move(activeAnimation);
            previousAnimationTimeSeconds = animationTimeSeconds;
            activeAnimation = name;
            animationTimeSeconds = 0.0;
            animationFrameIndex = 0;
        }

        return true;
    }

    const SpriteModelRig::Clip* timedMeleeClip() const noexcept
    {
        if (model && model->rig) {
            const auto& clips = model->rig->clips;
            const auto it = clips.find("attack");
            if (it != clips.end() && it->second.meleeImpactSeconds > 0.0) {
                return &it->second;
            }
        }
        return nullptr;
    }

    // Rigged attack clips start at the moment of the shot or bite.
    void restartModelAttack() noexcept
    {
        if (model && model->rig && activeAnimation == "attack") {
            previousAnimation.clear();
            animationTimeSeconds = 0.0;
            animationFrameIndex = 0;
        }
    }

    // Pushes the body away from a hit. The direction is that of the shot, in world space.
    void flinch(double directionX, double directionY, double strength) noexcept
    {
        const auto length = std::hypot(directionX, directionY);
        if (length <= 0.0) {
            return;
        }
        const auto [side, ahead] = toModel(directionX / length, directionY / length);
        constexpr double push = 9.0;
        motion.flinchPitchRate += push * strength * ahead;
        motion.flinchRollRate += push * strength * side;
    }

    // Moves the visible model after the sprite itself has moved and turned.
    void advanceModelMotion(double deltaSeconds) noexcept
    {
        if (!model || deltaSeconds <= 0.0) {
            return;
        }
        const auto ease = [&](double& value, double target, double perSecond) {
            value += (target - value) * (1.0 - std::exp(-perSecond * deltaSeconds));
        };
        const auto angle = [](double radians) { return std::remainder(radians, 2.0 * std::numbers::pi); };
        const auto unit = scale * model->scale;
        const auto* rig = model->rig ? &*model->rig : nullptr;

        if (!motion.started) {
            motion.started = true;
            motion.x = x;
            motion.y = y;
        }
        ease(motion.velocityX, (x - motion.x) / deltaSeconds, 12.0);
        ease(motion.velocityY, (y - motion.y) / deltaSeconds, 12.0);
        motion.x = x;
        motion.y = y;
        const auto speed = unit > 0.0 ? std::hypot(motion.velocityX, motion.velocityY) / unit : 0.0;
        const bool moving = speed > 0.12;

        // The legs follow the path while the torso keeps facing the target.
        const auto twist = rig && rig->torso ? 1.25 : rig && rig->head ? 0.5 : 0.0;
        auto path = moving ? angle(std::atan2(motion.velocityY, motion.velocityX) - facingRadians) : 0.0;
        if (moving) {
            // Around the side the previous choice wins, so the legs do not flicker between the two ways.
            const bool backwards = std::abs(path) > (motion.backwards ? 1.5 : 1.9);
            if (backwards != motion.backwards && rig && activeAnimation == "walk") {
                // The same pose, later on the reversed clip.
                const auto period = rig->clip("walk").seconds;
                animationTimeSeconds = period * std::ceil(2.0 * animationTimeSeconds / period) - animationTimeSeconds;
            }
            motion.backwards = backwards;
        }
        else {
            motion.backwards = false;
        }
        if (motion.backwards) {
            path = angle(path + std::numbers::pi);
        }
        const auto target = facingRadians + std::clamp(path, -twist, twist);

        constexpr double fastestTurn = 7.0;
        const auto current = modelFacingRadians.value_or(facingRadians);
        const auto remaining = angle(target - current);
        ease(motion.turnRate, std::clamp(remaining * 10.0, -fastestTurn, fastestTurn), 18.0);
        auto step = motion.turnRate * deltaSeconds;
        if (step * remaining < 0.0 || std::abs(step) > std::abs(remaining)) {
            step = std::abs(step) > std::abs(remaining) ? remaining : 0.0;
        }
        modelFacingRadians = current + step;

        const auto aim = std::clamp(angle(facingRadians - *modelFacingRadians), -twist, twist);
        ease(motion.torsoYaw, rig && rig->torso ? aim : 0.0, 14.0);
        const auto look = angle(lookRadians.value_or(facingRadians) - *modelFacingRadians - motion.torsoYaw);
        ease(motion.headYaw, std::clamp(look, -0.9, 0.9), 7.0);

        const auto* walk = rig && rig->clips.contains("walk") ? &rig->clip("walk") : nullptr;
        motion.strideRate = walk && walk->speed > 0.0 ? std::clamp(speed / walk->speed, 0.6, 1.9) : 1.0;
        const auto turning = moving ? 1.0 : (std::min)(1.0, std::abs(motion.turnRate) / 2.5);
        ease(motion.stepWeight, turning, 10.0);
        motion.walkSeconds += deltaSeconds * motion.strideRate * (motion.backwards ? -1.0 : 1.0);

        const auto [side, ahead] = unit > 0.0
            ? toModel(motion.velocityX / unit, motion.velocityY / unit) : std::pair{ 0.0, 0.0 };
        const auto weight = model->hover ? 0.22 : 0.035;
        ease(motion.leanForward, std::clamp(ahead * weight, -0.3, 0.3), 5.0);
        ease(motion.leanSide, std::clamp(side * weight - motion.turnRate * ahead * weight * 0.4, -0.3, 0.3), 5.0);

        for (auto left = (std::min)(deltaSeconds, 0.25); left > 0.0; left -= 1.0 / 120.0) {
            const auto time = (std::min)(left, 1.0 / 120.0);
            const auto spring = [time](double& value, double& rate) {
                rate += (-170.0 * value - 15.0 * rate) * time;
                value += rate * time;
            };
            spring(motion.flinchPitch, motion.flinchPitchRate);
            spring(motion.flinchRoll, motion.flinchRollRate);
        }
    }

    std::vector<SpriteModelRig::Bone> modelPose() const
    {
        auto pose = bodyPose();
        if (weaponTaken) {
            for (const auto bone : model->rig->weapon) {
                pose[bone] = {};
            }
        }
        return pose;
    }

    std::vector<SpriteModelRig::Bone> bodyPose() const
    {
        constexpr double blendSeconds = 0.14;
        const auto& rig = *model->rig;
        const auto poseOf = [&](const std::string& name, double time) {
            return rig.pose(name, name == "idle" ? time + idleOffsetSeconds
                : name == "walk" && motion.backwards ? -time : time);
        };
        auto pose = poseOf(activeAnimation, animationTimeSeconds);
        if (!previousAnimation.empty() && animationTimeSeconds < blendSeconds) {
            SpriteModelRig::blend(pose, poseOf(previousAnimation, previousAnimationTimeSeconds),
                static_cast<float>(1.0 - animationTimeSeconds / blendSeconds));
        }
        if (activeAnimation == "death") {
            return pose;
        }
        if (rig.torso && motion.stepWeight > 0.01 && activeAnimation != "walk" && rig.clips.contains("walk")) {
            SpriteModelRig::replaceLegs(pose, rig.pose("walk", motion.walkSeconds), *rig.torso,
                static_cast<float>(motion.stepWeight));
        }
        const auto pitch = static_cast<float>(std::clamp(motion.flinchPitch, -0.6, 0.6));
        const auto roll = static_cast<float>(std::clamp(motion.flinchRoll, -0.6, 0.6));
        if (rig.torso) {
            SpriteModelRig::turn(pose, *rig.torso, static_cast<float>(motion.torsoYaw), pitch, roll);
        }
        if (rig.head) {
            SpriteModelRig::turn(pose, *rig.head, static_cast<float>(motion.headYaw), pitch * 0.7f, roll * 0.7f);
        }
        return pose;
    }

    bool setAnimationOrFallback(
        const std::string& preferred,
        const std::string& fallback) noexcept
    {
        return setAnimation(preferred) || setAnimation(fallback);
    }

    const DirectionalSpriteFrames& activeFrames() const noexcept
    {
        const auto* clip = animation(activeAnimation);
        if (clip != nullptr
            && !clip->frameSets.empty()
            && !clip->frameSets[animationFrameIndex % clip->frameSets.size()].empty()) {
            return clip->frameSets[animationFrameIndex % clip->frameSets.size()];
        }

        if (clip != nullptr && !clip->frames.empty()) {
            return clip->frames;
        }

        const auto* idle = animation("idle");
        if (idle != nullptr
            && !idle->frameSets.empty()
            && !idle->frameSets[animationFrameIndex % idle->frameSets.size()].empty()) {
            return idle->frameSets[animationFrameIndex % idle->frameSets.size()];
        }

        if (idle != nullptr && !idle->frames.empty()) {
            return idle->frames;
        }

        return frames;
    }

    const SpriteFrame* frameForCamera(int cameraX, int cameraY) const noexcept
    {
        const auto& active = activeFrames();
        return active.frameForView(active.selectViewIndex(cameraX, cameraY, x, y, facingRadians));
    }

    void advanceAnimation(double deltaSeconds) noexcept
    {
        if (deltaSeconds <= 0.0) {
            return;
        }

        modelClockSeconds += deltaSeconds;
        if (model && model->rig && activeAnimation == "walk") {
            deltaSeconds *= motion.strideRate;
        }
        animationTimeSeconds += deltaSeconds;

        const auto* clip = animation(activeAnimation);
        if (clip == nullptr || clip->frameDurationMs <= 0.0 || clip->frameSets.empty()) {
            animationFrameIndex = 0;
            return;
        }

        const auto frameDurationSeconds = clip->frameDurationMs / 1000.0;
        if (frameDurationSeconds <= 0.0) {
            animationFrameIndex = 0;
            return;
        }

        const auto computedFrame =
            static_cast<size_t>(animationTimeSeconds / frameDurationSeconds);
        if (clip->loop) {
            animationFrameIndex = computedFrame % clip->frameSets.size();
        }
        else {
            animationFrameIndex = computedFrame >= clip->frameSets.size()
                ? clip->frameSets.size() - 1
                : computedFrame;
        }
    }

private:
    // A world direction as seen from the visible model: toward its +X side and ahead.
    std::pair<double, double> toModel(double directionX, double directionY) const noexcept
    {
        const auto heading = modelFacingRadians.value_or(facingRadians);
        const auto c = std::cos(heading), s = std::sin(heading);
        return { directionX * s - directionY * c, directionX * c + directionY * s };
    }
};
