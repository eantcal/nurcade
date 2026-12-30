// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Arsenal.h"

#include "AssetPath.h"
#include "EventText.h"
#include "JsonFields.h"
#include "Texture.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <utility>

namespace {

std::optional<CounterCorners> readCorners(const nlohmann::json& node)
{
    if (!node.is_array() || node.size() != 4) {
        return std::nullopt;
    }
    CounterCorners corners{};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        if (!node[i].is_array() || node[i].size() != 2 || !node[i][0].is_number() || !node[i][1].is_number()) {
            return std::nullopt;
        }
        corners[i] = { node[i][0].get<double>(), node[i][1].get<double>() };
    }
    return corners;
}

} // namespace

std::optional<ViewWeapon> loadViewWeapon(const std::string& file, const ArsenalSource& source)
{
    std::ifstream input(file);
    const auto document = input ? nlohmann::json::parse(input, nullptr, false) : nlohmann::json();
    if (!document.is_object() || !document.contains("animations") || !document["animations"].is_object()) {
        return std::nullopt;
    }
    const auto frameWidth = readJsonInt(document, "frameWidth", 320);
    const auto frameHeight = readJsonInt(document, "frameHeight", 220);
    if (frameWidth <= 0 || frameHeight <= 0) {
        return std::nullopt;
    }

    const auto directory = directoryOf(file);
    const auto section = [&document](const char* name) {
        const auto node = document.find(name);
        return node != document.end() && node->is_object() ? &*node : nullptr;
    };

    ViewWeapon weapon;
    weapon.setName(readJsonString(document, "weapon", "view_weapon"));
    weapon.setScreenHeightFraction(readJsonDouble(document, "screenHeightFraction", 0.45));
    weapon.setDamage(readJsonDouble(document, "damage", 0.0));
    weapon.setRangeCells(readJsonDouble(document, "rangeCells", 8.0));
    weapon.setProjectileSpeed(readJsonDouble(document, "projectileSpeedCells", 0.0));
    weapon.setPellets(readJsonInt(document, "pellets", 1));
    if (const auto* scope = section("scope")) {
        weapon.setScopeZoom(readJsonDouble(*scope, "zoom", 1.0));
    }
    if (const auto* counter = section("counter")) {
        const auto color = [counter](const char* name, Color fallback) {
            const auto text = readJsonString(*counter, name, {});
            char* end = nullptr;
            const auto value = text.size() == 7 && text[0] == '#' ? std::strtoul(text.c_str() + 1, &end, 16) : 0;
            return end && !*end ? static_cast<Color>(value) : fallback;
        };
        weapon.setCounterColors(color("color", 0x30D0FF), color("lowColor", 0xFF5A30));
    }
    weapon.setSilent(readJsonBool(document, "silent", false));
    if (const auto* fire = section("fireBehavior")) {
        weapon.setFireBehavior(
            readJsonBool(*fire, "automatic", false),
            readJsonDouble(*fire, "intervalMs", 0.0),
            readJsonDouble(*fire, "soundIntervalMs", 0.0));
    }
    else {
        weapon.setFireBehavior(
            readJsonBool(document, "automaticFire", false),
            readJsonDouble(document, "fireIntervalMs", 0.0));
    }
    if (const auto* sounds = section("sounds")) {
        if (const auto sound = readJsonString(*sounds, "fire", {}); !sound.empty()) {
            weapon.setFireSoundPath(joinPath(directory, sound));
        }
        if (const auto sound = readJsonString(*sounds, "hit", {}); !sound.empty()) {
            weapon.setHitSoundPath(joinPath(directory, sound));
        }
    }
    if (const auto* ammo = section("ammo")) {
        weapon.setAmmo(
            readJsonInt(*ammo, "magazineSize", 0),
            static_cast<int>(std::lround(readJsonInt(*ammo, "maxAmmo", 0) * source.ammo)),
            readJsonInt(*ammo, "initialAmmo", -1));
    }
    if (const auto* anchor = section("anchor")) {
        weapon.setAnchor(readJsonDouble(*anchor, "x", 0.5), readJsonDouble(*anchor, "y", 1.0));
    }
    if (const auto* offset = section("baseOffset")) {
        weapon.setBaseOffset(readJsonDouble(*offset, "x", 0.0), readJsonDouble(*offset, "y", 0.0));
    }
    if (const auto* bob = section("bob")) {
        weapon.setBob(
            readJsonBool(*bob, "enabled", true),
            readJsonDouble(*bob, "amount", 1.0),
            readJsonDouble(*bob, "amplitudeX", 6.0),
            readJsonDouble(*bob, "amplitudeY", 4.0),
            readJsonDouble(*bob, "frequencyHz", 3.0));
    }

    for (const auto& [name, node] : document["animations"].items()) {
        if (!node.is_object() || !node.contains("files") || !node["files"].is_array()) {
            continue;
        }
        ViewWeapon::Animation animation;
        animation.name = name;
        animation.frameDurationMs = readJsonDouble(node, "frameDurationMs", 100.0);
        animation.loop = readJsonBool(node, "loop", true);
        for (const auto& image : node["files"]) {
            if (!image.is_string()) {
                continue;
            }
            if (auto texture = source.loadTexture(
                    joinPath(directory, image.get<std::string>()), frameWidth, frameHeight)) {
                texture->setHasAlpha(true);
                animation.frames.push_back(std::move(texture));
            }
        }
        if (const auto counters = node.find("counters"); counters != node.end() && counters->is_array()) {
            for (const auto& corners : *counters) {
                animation.counters.push_back(readCorners(corners));
            }
        }
        weapon.addAnimation(std::move(animation));
    }
    return weapon.setAnimation("idle") ? std::optional(std::move(weapon)) : std::nullopt;
}

void Arsenal::load(const SceneLoader::Scene& scene, const ArsenalSource& source)
{
    *this = {};
    auto configs = scene.playerWeapons;
    if (configs.empty() && !scene.playerWeapon.file.empty()) {
        configs.push_back(scene.playerWeapon);
    }

    const auto open = [&source](const SceneLoader::PlayerWeapon& config) -> std::optional<ViewWeapon> {
        if (!config.visible || config.file.empty()) {
            return std::nullopt;
        }
        const auto path = joinPath(source.directory, config.file);
        auto weapon = loadViewWeapon(path, source);
        if (!weapon) {
            source.reportError("Failed to load player weapon metadata:\n" + path);
        }
        else if (config.screenHeightFraction > 0.0) {
            weapon->setScreenHeightFraction(config.screenHeightFraction);
        }
        if (weapon && config.initialAmmo >= 0) {
            const auto rounds = static_cast<int>(std::lround(config.initialAmmo * source.ammo));
            weapon->setAmmoCounts(rounds, std::max(0, rounds - weapon->magazineSize()));
        }
        return weapon;
    };

    m_bareHands = open(scene.unarmedWeapon);
    std::size_t preferred = 0;
    for (const auto& config : configs) {
        auto weapon = open(config);
        if (!weapon) {
            continue;
        }
        if (config.file == scene.playerWeapon.file) {
            preferred = m_entries.size();
        }
        m_entries.push_back({ config.file, std::move(*weapon), config.unlocked });
    }
    if (!equip(preferred)) {
        equipFirstUnlocked();
    }
}

const ViewWeapon* Arsenal::active() const noexcept
{
    return armed() ? &m_entries[m_active].weapon : m_bareHands ? &*m_bareHands : nullptr;
}

ViewWeapon* Arsenal::hand() noexcept
{
    return const_cast<ViewWeapon*>(std::as_const(*this).active());
}

std::size_t Arsenal::find(const std::string& file) const
{
    const auto entry = std::find_if(m_entries.begin(), m_entries.end(),
        [&file](const Entry& candidate) { return !file.empty() && sameAssetFile(candidate.file, file); });
    return entry == m_entries.end() ? kNone : static_cast<std::size_t>(entry - m_entries.begin());
}

bool Arsenal::equip(std::size_t index) noexcept
{
    if (index >= m_entries.size() || !m_entries[index].unlocked) {
        return false;
    }
    m_active = index;
    m_last = index;
    // Keys that are still held count as new presses for the new weapon.
    m_previous.fire = false;
    m_previous.reload = false;
    m_reloadPending = false;
    m_emptied = false;
    return true;
}

bool Arsenal::putAway() noexcept
{
    if (!armed() || !m_bareHands) {
        return false;
    }
    m_active = kNone;
    m_previous.fire = false;
    m_previous.reload = false;
    m_reloadPending = false;
    m_emptied = false;
    m_bareHands->setAnimation("idle");
    return true;
}

void Arsenal::replaceEmptyWeapon() noexcept
{
    m_emptied = false;
    // The last slots hold the strongest weapons.
    bool replaced = false;
    for (auto index = m_entries.size(); index-- > 0 && !replaced;) {
        const auto& weapon = m_entries[index].weapon;
        replaced = index != m_active && (!weapon.usesAmmo() || weapon.totalAmmo() > 0) && equip(index);
    }
    if (replaced || putAway()) {
        m_previous.fire = true; // A key that is still held must not use the new weapon.
    }
}

bool Arsenal::equipFirstUnlocked() noexcept
{
    m_active = kNone;
    const auto entry = std::find_if(m_entries.begin(), m_entries.end(),
        [](const Entry& candidate) { return candidate.unlocked; });
    return equip(static_cast<std::size_t>(entry - m_entries.begin()));
}

Arsenal::State Arsenal::state() const
{
    State state;
    for (const auto& entry : m_entries) {
        state.entries.push_back({ entry.file, entry.unlocked,
            entry.weapon.ammoInMagazine(), entry.weapon.reserveAmmo() });
    }
    if (armed()) {
        state.activeFile = m_entries[m_active].file;
    }
    return state;
}

void Arsenal::restore(const State& state)
{
    for (const auto& saved : state.entries) {
        const auto index = find(saved.file);
        if (index == kNone) {
            continue;
        }
        auto& entry = m_entries[index];
        entry.unlocked = saved.unlocked;
        if (entry.weapon.usesAmmo()) {
            entry.weapon.setAmmoCounts(saved.ammoInMagazine, saved.reserveAmmo);
        }
    }
    if (state.activeFile.empty() && !state.entries.empty() && putAway()) {
        return;
    }
    const auto saved = find(state.activeFile);
    if (!equip(saved == kNone ? m_active : saved)) {
        equipFirstUnlocked();
    }
}

Arsenal::Pickup Arsenal::pickUp(const std::string& file, bool equipNew)
{
    const auto index = find(file);
    if (index == kNone) {
        return Pickup::Unknown;
    }
    auto& entry = m_entries[index];
    if (!entry.unlocked) {
        entry.unlocked = true;
        if (equipNew || !armed()) {
            equip(index);
        }
        return Pickup::Unlocked;
    }
    if (index == m_active) {
        m_reloadPending = false;
    }
    if (!entry.weapon.usesAmmo() || !entry.weapon.refillAmmoToMax()) {
        return Pickup::Full;
    }
    if (!armed()) {
        equip(index);
    }
    return Pickup::Refilled;
}

std::string Arsenal::displayName(const std::string& file) const
{
    const auto index = find(file);
    if (index == kNone) {
        return {};
    }
    const auto& name = m_entries[index].weapon.name();
    return name.empty() ? "weapon" : prettifyEventName(name);
}

bool Arsenal::hasScope(const std::string& file) const
{
    const auto index = find(file);
    return index != kNone && m_entries[index].weapon.hasScope();
}

const ViewWeapon* Arsenal::refill() noexcept
{
    const auto refilled = [this](std::size_t index) -> const ViewWeapon* {
        if (index >= m_entries.size()) {
            return nullptr;
        }
        auto& [file, weapon, unlocked] = m_entries[index];
        const auto rounds = weapon.totalAmmo();
        if (!unlocked || !weapon.usesAmmo() || rounds >= weapon.maxAmmo()) {
            return nullptr;
        }
        weapon.refillAmmoToMax();
        if (rounds == 0) {
            equip(index);
        }
        m_reloadPending = false;
        m_emptied = false;
        return &weapon;
    };
    if (const auto* weapon = refilled(m_last)) {
        return weapon;
    }
    for (auto index = m_entries.size(); index-- > 0;) {
        if (m_entries[index].weapon.totalAmmo() == 0) {
            if (const auto* weapon = refilled(index)) {
                return weapon;
            }
        }
    }
    return nullptr;
}

bool Arsenal::unlockAll() noexcept
{
    bool changed = false;
    for (auto& entry : m_entries) {
        changed = !entry.unlocked || changed;
        entry.unlocked = true;
    }
    if (!armed()) {
        equipFirstUnlocked();
    }
    return changed;
}

Arsenal::Refill Arsenal::refillAll() noexcept
{
    auto result = Refill::NoAmmoWeapon;
    for (auto& entry : m_entries) {
        if (entry.unlocked && entry.weapon.usesAmmo()) {
            if (entry.weapon.refillAmmoToMax()) {
                result = Refill::Refilled;
            }
            else if (result == Refill::NoAmmoWeapon) {
                result = Refill::Full;
            }
        }
    }
    m_reloadPending = false;
    return result;
}

bool Arsenal::reload() noexcept
{
    auto& weapon = *hand();
    if (weapon.activeAnimationName() != "idle" || !weapon.canReload()) {
        return false;
    }
    m_reloadPending = false;
    weapon.setAiming(false);
    weapon.setAnimationOrFallback("reload", "idle");
    return weapon.reload();
}

Arsenal::Action Arsenal::operate(const Controls& controls)
{
    for (std::size_t index = 0; index < controls.select.size() && index < m_entries.size(); ++index) {
        if (controls.select[index] && !m_previous.select[index]) {
            equip(index);
        }
        m_previous.select[index] = controls.select[index];
    }
    if (controls.unarmed) {
        putAway();
    }
    for (std::size_t index = 0; index < m_entries.size(); ++index) {
        if (index != m_active) {
            m_entries[index].weapon.setAiming(false);
        }
    }

    Action action;
    auto* weapon = hand();
    if (!weapon) {
        return action;
    }
    const bool automatic = weapon->automaticFire();
    if (controls.fire && (automatic ? weapon->fireEventReady() : !m_previous.fire)) {
        const auto& animation = weapon->activeAnimationName();
        const bool ready = animation == "idle" || (automatic && animation == "fire");
        if (ready && weapon->canFire() && weapon->consumeRound()) {
            weapon->restartAnimationOrFallback("fire", "idle");
            weapon->markFireEventStarted();
            action.fired = true;
            action.fireSound = weapon->fireSoundReady();
            if (action.fireSound) {
                weapon->markFireSoundStarted();
            }
            if (weapon->needsReload()) {
                m_reloadPending = true;
            }
        }
        else if (ready) {
            action.reloaded = reload();
        }
        if (ready && weapon->usesAmmo() && weapon->totalAmmo() == 0) {
            m_emptied = true;
        }
    }
    if (controls.reload && !m_previous.reload) {
        action.reloaded = reload() || action.reloaded;
    }
    if (controls.aim && !m_previous.aim && weapon->activeAnimationName() != "reload") {
        weapon->setAiming(!weapon->aiming());
    }
    m_previous.aim = controls.aim;
    m_previous.fire = controls.fire;
    m_previous.reload = controls.reload;
    return action;
}

bool Arsenal::advance(double deltaSeconds, bool playerIsMoving) noexcept
{
    auto* weapon = hand();
    if (!weapon) {
        return false;
    }
    weapon->advance(deltaSeconds, playerIsMoving);
    if (m_emptied && weapon->activeAnimationName() == "idle") {
        replaceEmptyWeapon();
        return false;
    }
    return m_reloadPending && reload();
}
