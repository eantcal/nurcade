// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Pickups.h"

#include "EventText.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "TextCompare.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>

namespace {

constexpr const char* kKeySound = "effects/pickups/bling1.ogg";
constexpr const char* kAmmoSound = "effects/pickups/beep4.ogg"; // Weapons sound the same.
constexpr const char* kMedikitSound = "effects/pickups/beep5.ogg";
constexpr const char* kComputerSound = "effects/pickups/beep6.ogg"; // Recordings sound the same.

bool identifiedAs(const RuntimeSpriteInfo& info, const char* word)
{
    return containsIgnoreCase(info.spriteSet, word) || containsIgnoreCase(info.name, word);
}

std::string wholeNumber(double value)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.0f", value);
    return text;
}

PickupNotice takeWeapon(const std::string& file, Arsenal::Pickup result, const Arsenal& arsenal)
{
    const auto name = arsenal.displayName(file);
    switch (result) {
    case Arsenal::Pickup::Unlocked:
        return { kAmmoSound, "Weapon acquired: " + name + (arsenal.hasScope(file) ? ". Press Z to look through the scope." : "") };
    case Arsenal::Pickup::Refilled:
        return { kAmmoSound, name + " ammunition replenished" };
    default:
        return { kAmmoSound, name + " ammunition already full" };
    }
}

constexpr double kFullEnoughBattery = 0.9; // With more than this, another flashlight stays on the floor.

PickupNotice readComputer(PlayerKit& kit, const std::string& item, const WorldMap::MessageLogConfig& log)
{
    if (!kit.mapUnlocked) {
        kit.mapUnlocked = true;
        return { kComputerSound, formatEventMessage(log.mapUnlocked, item) };
    }
    if (!kit.mapShowsActors) {
        kit.mapShowsActors = true;
        return { kComputerSound, formatEventMessage(log.mapActorsUnlocked, item) };
    }
    if (!kit.mapShowsSupplies) {
        kit.mapShowsSupplies = true;
        return { kComputerSound,
            "Map updated. Green crosses show first aid kits. Cyan triangles show weapons." };
    }
    return { kComputerSound, {} };
}

// Nothing when the player has no use for the item now.
std::optional<PickupNotice> take(
    const RuntimeSpriteInfo& info, WorldMap& map, PlayerLife& life, PlayerKit& kit, Arsenal& arsenal)
{
    const auto& log = map.messageLog();
    const auto item = prettifyEventName(info.spriteSet);
    if (!info.recording.empty()) {
        // What stands on the floor stays there.
        return PickupNotice{ kComputerSound, {}, info.recording, info.fixed ? kInvalidSpriteIndex : info.spriteIndex };
    }
    if (isKeyPickup(info)) {
        if (kit.addKey(info.keyId)) {
            map.setDoorKeyring(kit.keys);
        }
        return PickupNotice{ kKeySound,
            formatEventMessage(log.keyPickup, info.keyId.empty() ? "access" : prettifyEventName(info.keyId)) };
    }
    if (!info.pickupWeapon.empty()) {
        // A weapon taken from an enemy goes straight to the hand. A full one stays on the body.
        const auto result = arsenal.pickUp(info.pickupWeapon, info.carrier);
        return result == Arsenal::Pickup::Unknown || (info.carrier && result == Arsenal::Pickup::Full)
            ? std::nullopt : std::optional(takeWeapon(info.pickupWeapon, result, arsenal));
    }
    if (isComputerPickup(info)) {
        return readComputer(kit, item, log);
    }
    if (isFlashlightPickup(info)) {
        if (kit.flashlight) {
            // Another one is worth its battery. The light stays as it is, unless the old battery was empty.
            if (map.flashlightBatterySeconds() <= 0.0 || kit.flashlightCharge > kFullEnoughBattery) {
                return std::nullopt;
            }
            kit.flashlightOn = kit.flashlightOn || kit.flashlightCharge <= 0.0;
            kit.flashlightCharge = 1.0;
            return PickupNotice{ kFlashlightSound, "New battery for the flashlight" };
        }
        kit.flashlight = kit.flashlightOn = true;
        kit.flashlightCharge = 1.0;
        return PickupNotice{ kFlashlightSound, "Flashlight on. Press F to switch it off and on." };
    }
    if (isAmmoPickup(info)) {
        const auto* weapon = arsenal.refill();
        return weapon
            ? std::optional(PickupNotice{ kAmmoSound,
                formatEventMessage(log.ammoPickup, item, std::to_string(weapon->totalAmmo())) })
            : std::nullopt;
    }
    auto& stats = life.stats;
    if (isMedikitPickup(info) && stats.health < stats.maxHealth - 0.5) {
        const auto healing = info.pickupHealth > 0.0 ? info.pickupHealth : stats.maxHealth * 0.35;
        stats.health = std::clamp(stats.health + healing, 0.0, stats.maxHealth);
        return PickupNotice{ kMedikitSound, formatEventMessage(log.healthPickup, item, wholeNumber(healing)) };
    }
    return std::nullopt;
}

} // namespace

bool PlayerKit::hasKey(const std::string& key) const
{
    return !key.empty() && std::find(keys.begin(), keys.end(), key) != keys.end();
}

bool PlayerKit::addKey(const std::string& key)
{
    if (key.empty() || hasKey(key)) {
        return false;
    }
    keys.push_back(key);
    return true;
}

bool PlayerKit::switchFlashlight() noexcept
{
    flashlightOn = flashlight && !flashlightOn && flashlightCharge > 0.0;
    return flashlight && flashlightCharge > 0.0;
}

bool PlayerKit::drainFlashlight(double seconds, double batterySeconds) noexcept
{
    if (!flashlightOn || batterySeconds <= 0.0 || seconds <= 0.0) {
        return false;
    }
    flashlightCharge = std::max(0.0, flashlightCharge - seconds / batterySeconds);
    flashlightOn = flashlightCharge > 0.0;
    return !flashlightOn;
}

double PlayerKit::flashlightStrength() const noexcept
{
    constexpr double low = 0.25, faintest = 0.35;
    return flashlightOn ? std::lerp(faintest, 1.0, std::min(1.0, flashlightCharge / low)) : 0.0;
}

const char* PlayerKit::missingLight() const noexcept
{
    return flashlight ? kFlashlightEmptyMessage : "You have no flashlight";
}

bool isKeyPickupIdentity(const std::string& name, const std::string& spriteSet)
{
    return containsIgnoreCase(spriteSet, "item_key")
        || containsIgnoreCase(spriteSet, "key_")
        || containsIgnoreCase(name, "key");
}

bool isKeyPickup(const RuntimeSpriteInfo& info)
{
    return isKeyPickupIdentity(info.name, info.spriteSet);
}

bool isComputerPickup(const RuntimeSpriteInfo& info)
{
    return info.unlocksMap || identifiedAs(info, "computer");
}

bool isAmmoPickup(const RuntimeSpriteInfo& info)
{
    return identifiedAs(info, "ammo");
}

bool isMedikitPickup(const RuntimeSpriteInfo& info)
{
    return info.pickupHealth > 0.0 || identifiedAs(info, "medikit") || identifiedAs(info, "medic");
}

bool isFlashlightPickup(const RuntimeSpriteInfo& info)
{
    return identifiedAs(info, "flashlight");
}

std::vector<PickupNotice> collectPickups(
    const Player& player, WorldMap& map, SpriteCollection& sprites,
    Combat& combat, PlayerLife& life, PlayerKit& kit, Arsenal& arsenal)
{
    std::vector<PickupNotice> notices;
    const auto [x, y] = player.getPosition();
    const auto cell = (map.getCellDx() + static_cast<double>(map.getCellDy())) * 0.5;
    for (auto& info : combat.props) {
        auto* sprite = info.consumed ? nullptr : sprites.get(info.spriteIndex);
        if (!sprite || !sprite->visible || (info.carrier && !combat.offersWeapon(info))) {
            continue;
        }
        // A terminal is used from in front of it.
        const auto reach = std::max({ cell * (info.fixed ? 0.75 : 0.32), sprite->collisionRadius, sprite->scale * 0.34 });
        if (std::hypot(sprite->x - x, sprite->y - y) > reach) {
            continue;
        }
        if (auto notice = take(info, map, life, kit, arsenal)) {
            sprite->visible = info.carrier || info.fixed;
            sprite->weaponTaken = info.carrier;
            info.consumed = true;
            combat.markConsumed(info);
            notices.push_back(std::move(*notice));
        }
    }
    return notices;
}
