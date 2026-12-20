// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Cheats.h"

#include "Arsenal.h"
#include "Pickups.h"
#include "PlayerLife.h"

#include <algorithm>

const char* giveAllKeys(PlayerKit& kit)
{
    bool changed = false;
    for (const auto* key : { "green", "blue", "red", "yellow" }) {
        changed = kit.addKey(key) || changed;
    }
    return changed ? "All keys enabled" : "All keys already enabled";
}

const char* giveAllWeapons(Arsenal& arsenal)
{
    return arsenal.unlockAll() ? "All weapons available" : "All weapons already available";
}

const char* refillAmmo(Arsenal& arsenal)
{
    switch (arsenal.refillAll()) {
    case Arsenal::Refill::NoAmmoWeapon:
        return "No ammo-based weapon available";
    case Arsenal::Refill::Full:
        return "Ammo already full";
    case Arsenal::Refill::Refilled:
        break;
    }
    return "Ammo refilled";
}

const char* refillEnergy(PlayerLife& life)
{
    const auto previous = life.stats.health;
    life.stats.health = std::max(0.0, life.stats.maxHealth);
    return life.stats.health > previous + 0.5 ? "Energy restored" : "Energy already full";
}
