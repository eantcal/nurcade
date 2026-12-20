// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>
#include <functional>

struct PlayerCombatStats {
    double maxHealth = 100.0;
    double health = 100.0;
};

enum class PlayerLifeState {
    Alive,
    Dying,
    Respawning
};

// Health, death and recovery attempts of the player, with the matching screen effects.
struct PlayerLife {
    static constexpr int initialLives = 3;
    static constexpr double secondsPerEnergyPoint = 300.0; // Time alone costs one point this often.
    static constexpr double deathFadeSeconds = 2.0;
    static constexpr double deathHoldSeconds = 1.25;

    enum class Event {
        None,
        RespawnDue, // The caller restores the scene and then calls revive().
        GameOver
    };

    PlayerCombatStats stats;
    PlayerLifeState state = PlayerLifeState::Alive;
    double deathElapsedSeconds = 0.0;
    bool deathCounted = false; // This death has already cost a recovery attempt.
    int livesRemaining = initialLives;
    bool gameOver = false;
    bool immortal = false;
    bool unlimitedAttempts = false; // A rule of the world. Death costs no lives.
    double damageFlashSeconds = 0.0;
    double energyPointSeconds = 0.0; // Since the last point lost to time.
    std::function<void()> onDeath;

    bool alive() const noexcept { return state == PlayerLifeState::Alive; }

    // Starts a new game. Immortality and unlimited attempts are settings, not progress.
    void restart()
    {
        stats = {};
        energyPointSeconds = 0.0;
        livesRemaining = initialLives;
        gameOver = false;
        revive();
    }

    void revive() noexcept
    {
        state = PlayerLifeState::Alive;
        deathElapsedSeconds = 0.0;
        deathCounted = false;
    }

    void takeDamage(double damage)
    {
        if (damage <= 0.0) {
            return;
        }
        if (!immortal) {
            stats.health = (std::max)(0.0, stats.health - damage);
        }
        damageFlashSeconds = (std::max)(damageFlashSeconds, 0.24 + (std::min)(damage / 100.0, 1.0) * 0.18);
        if (stats.health <= 0.0) {
            beginDeath();
        }
    }

    Event update(double deltaSeconds)
    {
        if (deltaSeconds <= 0.0 || gameOver) {
            return Event::None;
        }
        if (alive()) {
            if (!immortal) {
                // Whole points, so that full energy stays full in between.
                energyPointSeconds += deltaSeconds;
                while (energyPointSeconds >= secondsPerEnergyPoint) {
                    energyPointSeconds -= secondsPerEnergyPoint;
                    stats.health = (std::max)(0.0, stats.health - 1.0);
                }
            }
            if (stats.health <= 0.0) {
                beginDeath();
            }
            return Event::None;
        }

        deathElapsedSeconds += deltaSeconds;
        if (deathElapsedSeconds < deathFadeSeconds + deathHoldSeconds) {
            return Event::None;
        }
        if (livesRemaining <= 0) {
            gameOver = true;
            return Event::GameOver;
        }
        state = PlayerLifeState::Respawning;
        return Event::RespawnDue;
    }

    void updateDamageFlash(double deltaSeconds) noexcept
    {
        damageFlashSeconds = (std::max)(0.0, damageFlashSeconds - (std::max)(0.0, deltaSeconds));
    }

    // Opacity of the red overlays, from 0 to 1.
    double damageFlashOpacity() const noexcept
    {
        return damageFlashSeconds <= 0.0
            ? 0.0
            : (34.0 + (std::min)(damageFlashSeconds / 0.42, 1.0) * 112.0) / 255.0;
    }

    double deathOverlayOpacity() const noexcept
    {
        const auto strength = alive() ? 0.0
            : state == PlayerLifeState::Respawning ? 1.0
            : std::clamp(deathElapsedSeconds / deathFadeSeconds, 0.0, 1.0);
        return strength <= 0.0 ? 0.0 : (40.0 + strength * 180.0) / 255.0;
    }

private:
    void beginDeath()
    {
        if (immortal || !alive()) {
            return;
        }
        stats.health = 0.0;
        state = PlayerLifeState::Dying;
        deathElapsedSeconds = 0.0;
        if (!deathCounted) {
            deathCounted = true;
            if (!unlimitedAttempts) {
                livesRemaining = (std::max)(0, livesRemaining - 1);
            }
            if (onDeath) {
                onDeath();
            }
        }
    }
};
