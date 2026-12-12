// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>

class SimulationClock {
public:
    static constexpr double stepSeconds = 1.0 / 60.0;

    int advance(double elapsedSeconds) noexcept
    {
        // A stall can trigger at most six catch-up steps. Preserve fractional time.
        m_pendingSteps += std::clamp(elapsedSeconds, 0.0, 0.1) / stepSeconds;
        const auto steps = static_cast<int>(m_pendingSteps + 1e-9);
        m_pendingSteps -= steps;
        return steps;
    }

    void reset() noexcept { m_pendingSteps = 0.0; }

private:
    double m_pendingSteps = 0.0;
};
