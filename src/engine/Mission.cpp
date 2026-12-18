// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Mission.h"

#include "JsonFields.h"
#include "Lifts.h"
#include "Pickups.h"

#include <algorithm>

namespace {

bool isMissionItem(const RuntimeSpriteInfo& info)
{
    return isKeyPickup(info) || !info.pickupWeapon.empty() || isComputerPickup(info)
        || isAmmoPickup(info) || isMedikitPickup(info);
}

bool enemyKilled(const Combat& combat, const std::string& key)
{
    for (const auto& actor : combat.actors) {
        if (actor.persistenceKey == key) {
            return actor.dead || actor.health <= 0.0;
        }
    }
    const auto state = combat.ledger.actors.find(key);
    return state != combat.ledger.actors.end() && state->second.dead;
}

bool itemCollected(const Combat& combat, const std::string& key)
{
    for (const auto& info : combat.props) {
        if (info.persistenceKey == key) {
            return info.consumed;
        }
    }
    const auto state = combat.ledger.consumed.find(key);
    return state != combat.ledger.consumed.end() && state->second;
}

bool propDestroyed(const Combat& combat, const std::string& key)
{
    const auto state = combat.ledger.exploded.find(key);
    return state != combat.ledger.exploded.end() && state->second;
}

// For scenes that do not come from a world document.
GameCompletionStats currentLevelStats(const Combat& combat)
{
    GameCompletionStats stats;
    for (const auto& actor : combat.actors) {
        if (actor.maxHealth > 0.0 && actor.chasePlayer) {
            ++stats.totalEnemies;
            stats.killedEnemies += actor.dead || actor.health <= 0.0;
        }
    }
    for (const auto& info : combat.props) {
        if (isMissionItem(info)) {
            ++stats.totalItems;
            stats.acquiredItems += info.consumed;
        }
        else if (info.breakable() && std::none_of(combat.actors.begin(), combat.actors.end(),
                [&](const auto& actor) { return actor.spriteIndex == info.spriteIndex; })) {
            ++stats.totalDestructibleProps;
            stats.destroyedProps += info.consumed;
        }
        if (isKeyPickup(info)) {
            ++stats.totalKeys;
            stats.collectedKeys += info.consumed;
        }
    }
    return stats;
}

} // namespace

void Mission::load(const std::string& worldPath, const nlohmann::json& world)
{
    *this = {};
    if (!world.is_object()) {
        return;
    }

    const auto layers = world.find("layers");
    if (layers == world.end() || !layers->is_array() || layers->empty()) {
        addSprites(worldPath, {}, world, {});
    }
    else {
        // Sprites outside the levels appear on all of them: their enemies count once for each level.
        addSprites(worldPath, {}, world, { .enemies = false });
        for (const auto& layer : *layers) {
            if (layer.is_object()) {
                const auto id = readJsonString(layer, "id", {});
                addSprites(worldPath, id, world, { .keys = false, .items = false, .props = false });
                addSprites(worldPath, id, layer, {});
            }
        }
    }

    if (const auto goal = world.find("gameGoal"); goal != world.end() && goal->is_object()) {
        m_goal.layerId = readJsonString(*goal, "layer", {});
        m_goal.requiredKey = readJsonString(*goal, "requiredKey", {});
        m_goal.row = readJsonInt(*goal, "row", -1);
        m_goal.column = readJsonInt(*goal, "column", -1);
        m_goal.configured = !m_goal.layerId.empty() && m_goal.row >= 0 && m_goal.column >= 0;
    }
}

void Mission::addSprites(const std::string& worldPath, const std::string& layerId,
    const nlohmann::json& node, const Scope& scope)
{
    const auto sprites = node.find("spriteInstances");
    if (sprites == node.end() || !sprites->is_array()) {
        return;
    }
    for (const auto& entry : *sprites) {
        if (!entry.is_object() || !readJsonBool(entry, "visible", true)) {
            continue;
        }
        SceneLoader::SpriteInstance instance;
        instance.name = readJsonString(entry, "name", {});
        instance.spriteSet = readJsonString(entry, "spriteSet", {});
        instance.xCell = readJsonDouble(entry, "xCell", 0.0);
        instance.yCell = readJsonDouble(entry, "yCell", 0.0);
        const auto key = runtimeSpritePersistenceKey(worldPath, layerId, instance);
        if (key.empty()) {
            continue;
        }
        const auto add = [&key](std::vector<std::string>& list) {
            const bool added = std::find(list.begin(), list.end(), key) == list.end();
            if (added) {
                list.push_back(key);
            }
            return added;
        };

        RuntimeSpriteInfo info;
        info.name = instance.name;
        info.spriteSet = instance.spriteSet;
        info.pickupHealth = readJsonDouble(entry, "pickupHealth", 0.0);
        info.pickupWeapon = readJsonString(entry, "pickupWeapon", {});
        info.unlocksMap = readJsonBool(entry, "unlocksMap", false);
        const bool enemy = readJsonDouble(entry, "maxHealth", 0.0) > 0.0 && readJsonBool(entry, "chasePlayer", false);
        const bool item = isMissionItem(info);
        const auto response = entry.find("damageResponse");
        const bool breakable = readJsonBool(entry, "explosive", false)
            || (response != entry.end() && response->is_object());

        if (scope.enemies && enemy) {
            add(m_enemies);
        }
        if (scope.keys && isKeyPickup(info) && add(m_keys)) {
            m_keyLayers[keyIdFromSpriteIdentity(info.name, info.spriteSet)] = layerId;
        }
        if (scope.items && item) {
            add(m_items);
        }
        if (scope.props && breakable && !enemy && !item) {
            add(m_props);
        }
    }
}

GameCompletionStats Mission::stats(const Combat& combat) const
{
    if (m_enemies.empty() && m_keys.empty() && m_items.empty() && m_props.empty()) {
        return currentLevelStats(combat);
    }
    const auto count = [&combat](const std::vector<std::string>& keys, auto done) {
        return static_cast<int>(std::count_if(keys.begin(), keys.end(),
            [&](const std::string& key) { return done(combat, key); }));
    };
    return {
        .totalEnemies = static_cast<int>(m_enemies.size()),
        .killedEnemies = count(m_enemies, enemyKilled),
        .totalKeys = static_cast<int>(m_keys.size()),
        .collectedKeys = count(m_keys, itemCollected),
        .totalItems = static_cast<int>(m_items.size()),
        .acquiredItems = count(m_items, itemCollected),
        .totalDestructibleProps = static_cast<int>(m_props.size()),
        .destroyedProps = count(m_props, propDestroyed)
    };
}

std::string Mission::objective(const PlayerKit& kit, const Lifts& lifts) const
{
    if (!m_goal.configured) {
        return {};
    }
    return kit.opens(m_goal.requiredKey) ? "Reach " + lifts.displayName(m_goal.layerId)
                                         : "Find the " + m_goal.requiredKey + " key";
}
