// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <cmath>
#include <cstdio>
#include <string>

// In-game time of day. Five real minutes cover one game hour.
class VirtualClock {
public:
    static constexpr double gameSecondsPerRealSecond = 12.0;
    static constexpr double startHour = 19.5; // Dusk.

    void advance(double realSeconds) noexcept
    {
        if (realSeconds > 0.0) {
            m_hours = std::fmod(m_hours + realSeconds * gameSecondsPerRealSecond / 3600.0, 24.0);
        }
    }

    void setHour(double hour) noexcept
    {
        m_hours = std::fmod(std::fmod(hour, 24.0) + 24.0, 24.0);
    }

    void reset() noexcept { m_hours = startHour; }

    double hours() const noexcept { return m_hours; }

    int minuteOfDay() const noexcept
    {
        // The epsilon absorbs rounding from summing many simulation steps.
        return static_cast<int>(m_hours * 60.0 + 1e-6) % (24 * 60);
    }

    std::string text() const
    {
        const auto minutes = minuteOfDay();
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d", minutes / 60, minutes % 60);
        return buffer;
    }

private:
    double m_hours = startHour;
};
