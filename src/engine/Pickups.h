// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Arsenal.h"
#include "Combat.h"
#include "PlayerLife.h"

#include <string>
#include <vector>

class Player;
class SpriteCollection;
class WorldMap;

// What the player has found, besides weapons.
struct PlayerKit {
    std::vector<std::string> keys; // In the order they were found.
    // Every computer adds one of these to the floor map.
    bool mapUnlocked = false;
    bool mapShowsActors = false;
    bool mapShowsSupplies = false;
    bool flashlight = false;
    bool flashlightOn = false;
    double flashlightCharge = 1.0; // What is left of the battery, from zero to one.

    bool hasKey(const std::string& key) const;
    // Transitions without a key are open to everyone.
    bool opens(const std::string& requiredKey) const { return requiredKey.empty() || hasKey(requiredKey); }
    bool addKey(const std::string& key); // False when the player already has it.
    bool switchFlashlight() noexcept; // False when the player has none, or its battery is empty.
    // Uses the battery while the light is on. True at the moment when it goes out.
    bool drainFlashlight(double seconds, double batterySeconds) noexcept;
    double flashlightStrength() const noexcept; // From zero to one. A nearly empty battery gives less light.
    const char* missingLight() const noexcept; // Why the light does not go on.
    void forgetMap() noexcept { mapUnlocked = mapShowsActors = mapShowsSupplies = false; }
};

bool isKeyPickupIdentity(const std::string& name, const std::string& spriteSet);
bool isKeyPickup(const RuntimeSpriteInfo& info);
bool isComputerPickup(const RuntimeSpriteInfo& info);
bool isAmmoPickup(const RuntimeSpriteInfo& info);
bool isMedikitPickup(const RuntimeSpriteInfo& info);
bool isFlashlightPickup(const RuntimeSpriteInfo& info);

inline constexpr const char* kFlashlightEmptyMessage = "The flashlight battery is empty. Find another flashlight.";
inline constexpr const char* kFlashlightSound = "effects/pickups/flashlight.wav"; // Relative to the world.

// One collected item, for the player's ears and eyes.
struct PickupNotice {
    const char* sound = nullptr; // Relative to the world.
    std::string message; // May be empty.
    std::string recording; // For the guide. May be empty.
    std::size_t spriteIndex = kInvalidSpriteIndex; // The recording, while the player hands it over.
};

// Collects the items within reach that the player can use.
std::vector<PickupNotice> collectPickups(
    const Player& player, WorldMap& map, SpriteCollection& sprites,
    Combat& combat, PlayerLife& life, PlayerKit& kit, Arsenal& arsenal);
