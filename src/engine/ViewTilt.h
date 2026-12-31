// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Plasma.h"
#include "Player.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// Looks up and down while a key is held: slowly at first, to aim, then faster.
class ViewTilt {
public:
    static constexpr double kTurnedDegrees = 65.0; // Where the renderer turns the camera.
    static constexpr double kShiftedDegrees = 30.0; // Where it only moves the picture, which stretches it.

    // The classic renderer keeps the small range of the player.
    static void setReach(Player& camera, const WorldMap& map, double degrees)
    {
        camera.setSlopeLimit(static_cast<int>(viewSlope(std::tan(radians(degrees)), map)));
    }

    // Up is 1 and down is -1. The sight of a weapon slows it down.
    void advance(Player& camera, const WorldMap& map, int direction, double seconds, double zoom = 1.0)
    {
        if (direction == 0 || direction != m_direction) {
            m_direction = direction;
            m_seconds = 0.0;
            if (direction == 0) {
                return;
            }
        }
        m_seconds += seconds;
        const auto speed = std::lerp(kSlowest, kFastest, std::clamp((m_seconds - kSlowSeconds) / kRampSeconds, 0.0, 1.0));
        const auto angle = std::clamp(std::atan(viewClimb(camera, map)) + direction * radians(speed) * seconds / zoom, -1.5, 1.5);
        const auto slope = static_cast<int>(std::round(viewSlope(std::tan(angle), map)));
        camera.setSlope(direction > 0 ? (std::max)(slope, camera.getSlope() + 1) : (std::min)(slope, camera.getSlope() - 1));
    }

private:
    static constexpr double kSlowest = 18.0, kFastest = 75.0; // Degrees per second.
    static constexpr double kSlowSeconds = 0.15, kRampSeconds = 0.45;

    static constexpr double radians(double degrees) { return degrees * std::numbers::pi / 180.0; }

    int m_direction = 0;
    double m_seconds = 0.0;
};
