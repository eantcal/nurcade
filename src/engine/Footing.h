// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "WorldMap.h"

class Combat;
class Player;
class SpriteCollection;

// Softens the fall from a ledge or a step up after the player has walked.
// The ground below the player changes at once and the eyes follow.
void softenStep(Player& player, const WorldMap& map, WorldMap::Point2d previous);

// Raises the view while the player steps over a crate, a toolbox or an ammunition box.
// Call it at every simulation step.
void easeViewHeight(Player& player, const WorldMap& map, const SpriteCollection& sprites, const Combat& combat);
