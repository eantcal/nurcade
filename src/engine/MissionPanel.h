// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"
#include "Mission.h"

#include <string>

// The orders of the mission. The game waits behind them.
void drawBriefing(HudCanvas& canvas, const HudRect& viewport, const MissionPlan& plan);
std::string spokenBriefing(const MissionPlan& plan); // For text-to-speech.

void drawMissionStatus(HudCanvas& canvas, const HudRect& viewport, const MissionPlan& plan,
    const GameCompletionStats& stats);

// What the train or the pilot answers to a player who arrives too early.
std::string lockedGoalMessage(const MissionPlan& plan, const GameCompletionStats& stats);
