// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "AmmoCounter.h"
#include "Texture.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class ViewWeapon {
public:
    struct Animation {
        std::string name;
        std::vector<std::shared_ptr<Texture>> frames;
        double frameDurationMs = 0.0;
        bool loop = true;
        std::vector<std::optional<CounterCorners>> counters; // The display in each frame. May be shorter.
    };

    struct FramePlacement {
        std::shared_ptr<const Texture> texture;
        int x;
        int y;
        int width;
        int height;
    };

    void setName(std::string name);
    const std::string& name() const noexcept;

    void setScreenHeightFraction(double value) noexcept;
    double screenHeightFraction() const noexcept;

    void setDamage(double value) noexcept;
    double damage() const noexcept;

    void setRangeCells(double value) noexcept;
    double rangeCells() const noexcept;

    // Speed of a shot that flies. Zero for a weapon that hits at once.
    void setProjectileSpeed(double cellsPerSecond) noexcept { m_projectileSpeed = cellsPerSecond > 0.0 ? cellsPerSecond : 0.0; }
    double projectileSpeedCells() const noexcept { return m_projectileSpeed; }

    // How many bullets leave at each shot. More than one spread out. It changes the marks, not the damage.
    void setPellets(int value) noexcept { m_pellets = value > 1 ? value : 1; }
    int pellets() const noexcept { return m_pellets; }

    void setFireSoundPath(std::string path);
    const std::string& fireSoundPath() const noexcept;

    // Played when the shot hurts something, besides the fire sound.
    void setHitSoundPath(std::string path) { m_hitSoundPath = std::move(path); }
    const std::string& hitSoundPath() const noexcept { return m_hitSoundPath; }

    // Nobody hears a silent weapon.
    void setSilent(bool value) noexcept { m_silent = value; }
    bool silent() const noexcept { return m_silent; }

    void setAmmo(int magazineSize, int maxAmmo, int initialAmmo = -1) noexcept;
    bool usesAmmo() const noexcept;
    int magazineSize() const noexcept;
    int maxAmmo() const noexcept;
    int ammoInMagazine() const noexcept;
    int reserveAmmo() const noexcept;
    int totalAmmo() const noexcept;
    void setAmmoCounts(int ammoInMagazine, int reserveAmmo) noexcept;
    bool canFire() const noexcept;
    bool consumeRound() noexcept;
    bool refillAmmoToMax() noexcept;
    bool canReload() const noexcept;
    bool reload() noexcept;
    bool needsReload() const noexcept;

    // Colors of the rounds on the display of the weapon, as in its images. The second one warns when few are left.
    void setCounterColors(Color color, Color low) noexcept;

    // Magnification of the telescopic sight. One for a weapon without it.
    void setScopeZoom(double value) noexcept { m_scopeZoom = value > 1.0 ? value : 1.0; }
    bool hasScope() const noexcept { return m_scopeZoom > 1.0; }
    void setAiming(bool value) noexcept { m_aiming = value && hasScope(); }
    bool aiming() const noexcept { return m_aiming; }
    double zoom() const noexcept { return m_aiming ? m_scopeZoom : 1.0; }

    void setAnchor(double x, double y) noexcept;
    double anchorX() const noexcept;
    double anchorY() const noexcept;

    void setBaseOffset(double x, double y) noexcept;
    double baseOffsetX() const noexcept;
    double baseOffsetY() const noexcept;

    void setBob(double amplitudeX, double amplitudeY, double frequencyHz) noexcept;
    void setBob(
        bool enabled,
        double amount,
        double amplitudeX,
        double amplitudeY,
        double frequencyHz) noexcept;
    bool bobEnabled() const noexcept;
    double bobAmountScale() const noexcept;
    double bobOffsetX() const noexcept;
    double bobOffsetY() const noexcept;

    void addAnimation(Animation animation);
    bool setAnimation(const std::string& name) noexcept;
    bool setAnimationOrFallback(
        const std::string& name,
        const std::string& fallback) noexcept;
    bool restartAnimation(const std::string& name) noexcept;
    bool restartAnimationOrFallback(
        const std::string& name,
        const std::string& fallback) noexcept;
    const std::string& activeAnimationName() const noexcept;

    void setFireBehavior(
        bool automatic,
        double intervalMs,
        double soundIntervalMs = 0.0) noexcept;
    bool automaticFire() const noexcept;
    bool fireEventReady() const noexcept;
    void markFireEventStarted() noexcept;
    bool fireSoundReady() const noexcept;
    void markFireSoundStarted() noexcept;

    void advance(double deltaSeconds, bool playerIsMoving) noexcept;
    const Texture* currentFrame() const noexcept;
    // The resting look, for inventory icons.
    const Texture* idleFrame() const noexcept;
    std::optional<FramePlacement> framePlacement(int viewportWidth, int viewportHeight) const noexcept;

private:
    std::shared_ptr<const Texture> currentFrameTexture() const noexcept;
    int roundsShown(const Animation& animation) const noexcept;
    const Animation* activeAnimation() const noexcept;

    std::string m_name;
    std::vector<Animation> m_animations;
    std::string m_activeAnimation;
    double m_animationTimeSeconds = 0.0;
    size_t m_frameIndex = 0;

    double m_screenHeightFraction = 0.45;
    double m_damage = 0.0;
    double m_rangeCells = 8.0;
    double m_projectileSpeed = 0.0;
    std::string m_fireSoundPath;
    int m_pellets = 1;
    std::string m_hitSoundPath;
    bool m_silent = false;
    bool m_usesAmmo = false;
    int m_magazineSize = 0;
    int m_maxAmmo = 0;
    int m_ammoInMagazine = 0;
    int m_reserveAmmo = 0;
    int m_roundsBeforeReload = 0;
    Color m_counterColor = 0x30D0FF;
    Color m_lowCounterColor = 0xFF5A30;
    // The last frame with its rounds, and the last view through the sight.
    struct DrawnFrame {
        std::shared_ptr<const Texture> source;
        int rounds = -1;
        std::shared_ptr<const Texture> image;
    };
    mutable DrawnFrame m_drawnFrame;
    mutable std::shared_ptr<const Texture> m_scopeImage;
    double m_scopeZoom = 1.0;
    bool m_aiming = false;
    double m_anchorX = 0.5;
    double m_anchorY = 1.0;
    double m_baseOffsetX = 0.0;
    double m_baseOffsetY = 0.0;

    bool m_bobEnabled = true;
    double m_bobAmountScale = 1.0;
    double m_bobAmplitudeX = 6.0;
    double m_bobAmplitudeY = 4.0;
    double m_bobFrequencyHz = 3.0;
    double m_bobPhase = 0.0;
    double m_bobAmount = 0.0;
    double m_bobOffsetX = 0.0;
    double m_bobOffsetY = 0.0;

    bool m_automaticFire = false;
    double m_fireIntervalSeconds = 0.0;
    double m_fireCooldownSeconds = 0.0;
    double m_fireSoundIntervalSeconds = 0.0;
    double m_fireSoundCooldownSeconds = 0.0;
};
