// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

class Arsenal;
struct PlayerKit;
struct PlayerLife;

// The commands of the Game menu. Each returns the message for the player.
const char* giveAllKeys(PlayerKit& kit);
const char* giveAllWeapons(Arsenal& arsenal);
const char* refillAmmo(Arsenal& arsenal);
const char* refillEnergy(PlayerLife& life);
