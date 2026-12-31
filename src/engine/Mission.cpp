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
        || isAmmoPickup(info) || isMedikitPickup(info) || isFlashlightPickup(info);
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

// Its passage closed before it came through.
bool enemyShutOut(const Combat& combat, const std::string& key)
{
    const auto state = combat.ledger.actors.find(key);
    return state == combat.ledger.actors.end() || (!state->second.visible && !state->second.dead);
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

void Mission::load(const std::string& worldPath, const nlohmann::json& world, Difficulty difficulty)
{
    *this = {};
    if (!world.is_object()) {
        return;
    }

    if (const auto mission = world.find("mission"); mission != world.end() && mission->is_object()) {
        m_plan.title = readJsonString(*mission, "title", {});
        m_plan.nodeSpriteSet = readJsonString(*mission, "nodeSpriteSet", {});
        m_plan.exitName = readJsonString(*mission, "exitName", {});
        m_plan.exitObjective = readJsonString(*mission, "exitObjective", {});
        m_plan.completionTitle = readJsonString(*mission, "completionTitle", m_plan.completionTitle);
        m_plan.nextWorld = readJsonString(*mission, "nextWorld", {});
        m_plan.nextWorldPrompt = readJsonString(*mission, "nextWorldPrompt", "CONTINUE");
        m_plan.firstWorld = readJsonString(*mission, "firstWorld", {});
        if (const auto captive = mission->find("captive"); captive != mission->end() && captive->is_object()) {
            m_plan.captiveName = readJsonString(*captive, "name", m_plan.captiveName);
            m_plan.captiveThanks = readJsonString(*captive, "thanks", m_plan.captiveThanks);
            m_plan.captiveVoice = voiceFromName(readJsonString(*captive, "voice", "")).value_or(Voice::Captive);
        }
        if (const auto remarks = mission->find("remarks"); remarks != mission->end() && remarks->is_array()) {
            for (const auto& remark : *remarks) {
                if (remark.is_object()) {
                    m_plan.remarks.push_back({ readJsonString(remark, "layer", {}), readJsonDouble(remark, "xCell", 0.0),
                        readJsonDouble(remark, "yCell", 0.0), readJsonDouble(remark, "radiusCells", 2.0),
                        readJsonString(remark, "text", {}) });
                }
            }
        }
        if (const auto purge = mission->find("purge"); purge != mission->end() && purge->is_object()) {
            m_plan.purge = true;
            m_plan.purgeMessage = readJsonString(*purge, "message", {});
            m_plan.purgeSound = readJsonString(*purge, "sound", {});
        }
        if (const auto ending = mission->find("ending"); ending != mission->end() && ending->is_object()) {
            m_plan.endingSeconds = std::clamp(readJsonDouble(*ending, "seconds", 6.0), 0.0, 60.0);
            m_plan.endingMessage = readJsonString(*ending, "message", {});
            m_plan.endingSound = readJsonString(*ending, "sound", {});
        }
        m_plan.restartOnDeath = readJsonBool(*mission, "restartOnDeath", false);
        m_plan.losesWeapons = readJsonBool(*mission, "losesWeapons", false);
        if (const auto lines = mission->find("briefing"); lines != mission->end() && lines->is_array()) {
            for (const auto& line : *lines) {
                if (line.is_string()) {
                    m_plan.briefing.push_back(line.get<std::string>());
                }
            }
        }
    }

    m_recordings = readRecordings(world);

    const auto layers = world.find("layers");
    if (layers == world.end() || !layers->is_array() || layers->empty()) {
        addSprites(worldPath, {}, world, { .difficulty = difficulty });
    }
    else {
        // Sprites outside the levels appear on all of them: their enemies count once for each level.
        addSprites(worldPath, {}, world, { .enemies = false, .difficulty = difficulty });
        for (const auto& layer : *layers) {
            if (layer.is_object()) {
                const auto id = readJsonString(layer, "id", {});
                m_layers.push_back(id);
                addSprites(worldPath, id, world, { .keys = false, .items = false, .props = false, .difficulty = difficulty });
                addSprites(worldPath, id, layer, { .difficulty = difficulty });
            }
        }
    }

    // Nobody explores a moving train.
    if (const auto routes = world.find("layerTransitions"); routes != world.end() && routes->is_array()) {
        for (const auto& route : *routes) {
            if (route.is_object() && readJsonDouble(route, "automaticSeconds", 0.0) > 0.0) {
                std::erase(m_layers, readJsonString(route, "fromLayer", {}));
            }
        }
    }

    if (const auto goal = world.find("gameGoal"); goal != world.end() && goal->is_object()) {
        m_goal.layerId = readJsonString(*goal, "layer", {});
        m_goal.requiredKey = readJsonString(*goal, "requiredKey", {});
        m_goal.row = readJsonInt(*goal, "row", -1);
        m_goal.rows = std::max(1, readJsonInt(*goal, "rows", 1));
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
        if (!entry.is_object() || !readJsonBool(entry, "visible", true)
            || scope.difficulty < difficultyFromCode(readJsonString(entry, "fromDifficulty", {})).value_or(Difficulty::Tourist)) {
            continue;
        }
        SceneLoader::SpriteInstance instance;
        instance.name = readJsonString(entry, "name", {});
        instance.spriteSet = readJsonString(entry, "spriteSet", {});
        instance.xCell = readJsonDouble(entry, "xCell", 0.0);
        instance.yCell = readJsonDouble(entry, "yCell", 0.0);
        if (instance.name == "mission_captive") {
            m_captive = { layerId, instance.xCell, instance.yCell };
        }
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

        if (const auto id = readJsonString(entry, "recording", {}); scope.items && !id.empty()) {
            if (const auto* heard = recording(id); heard && heard->needed()) {
                m_neededRecordings.push_back({ id, key, layerId, instance.xCell, instance.yCell });
            }
        }

        RuntimeSpriteInfo info;
        info.name = instance.name;
        info.spriteSet = instance.spriteSet;
        info.pickupHealth = readJsonDouble(entry, "pickupHealth", 0.0);
        info.pickupWeapon = readJsonString(entry, "pickupWeapon", {});
        info.unlocksMap = readJsonBool(entry, "unlocksMap", false);
        const bool enemy = readJsonDouble(entry, "maxHealth", 0.0) > 0.0 && readJsonBool(entry, "chasePlayer", false);
        const bool item = !enemy && isMissionItem(info); // An enemy may carry a weapon.
        const auto response = entry.find("damageResponse");
        const bool breakable = readJsonBool(entry, "explosive", false)
            || (response != entry.end() && response->is_object());

        if (scope.enemies && enemy) {
            add(m_enemies);
            if (SceneLoader::SpriteInstance source; !(source.name = readJsonString(entry, "portal", {})).empty()) {
                m_portals[key] = runtimeSpritePersistenceKey(worldPath, layerId, source);
            }
        }
        if (scope.keys && isKeyPickup(info) && add(m_keys)) {
            m_keyLayers[keyIdFromSpriteIdentity(info.name, info.spriteSet)] = layerId;
        }
        if (scope.items && item) {
            add(m_items);
        }
        if (scope.props && breakable && !enemy && !item) {
            if (!m_plan.nodeSpriteSet.empty() && instance.spriteSet == m_plan.nodeSpriteSet) {
                m_nodes.push_back({ key, layerId });
            }
            else {
                add(m_props);
            }
        }
    }
}

const Recording* Mission::recording(const std::string& id) const
{
    const auto found = m_recordings.find(id);
    return found != m_recordings.end() ? &found->second : nullptr;
}

const Mission::RecordingPlace* Mission::nextRecording(const Combat& combat) const
{
    const auto next = std::find_if(m_neededRecordings.begin(), m_neededRecordings.end(),
        [&combat](const RecordingPlace& place) { return !itemCollected(combat, place.persistenceKey); });
    return next != m_neededRecordings.end() ? &*next : nullptr;
}

bool Mission::nodesKnown(const Combat& combat) const
{
    return std::none_of(m_neededRecordings.begin(), m_neededRecordings.end(), [&](const RecordingPlace& place) {
        return recording(place.id)->revealsNodes && !itemCollected(combat, place.persistenceKey);
    });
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
        .killedEnemies = count(m_enemies, [this](const Combat& fought, const std::string& key) {
            const auto portal = m_portals.find(key);
            return enemyKilled(fought, key)
                || (portal != m_portals.end() && propDestroyed(fought, portal->second) && enemyShutOut(fought, key));
        }),
        .totalKeys = static_cast<int>(m_keys.size()),
        .collectedKeys = count(m_keys, itemCollected),
        .totalItems = static_cast<int>(m_items.size()),
        .acquiredItems = count(m_items, itemCollected),
        .totalDestructibleProps = static_cast<int>(m_props.size()),
        .destroyedProps = count(m_props, propDestroyed),
        .totalNodes = nodesKnown(combat) ? static_cast<int>(m_nodes.size()) : 0,
        .destroyedNodes = nodesKnown(combat) ? static_cast<int>(m_nodes.size()) - remainingNodes(combat) : 0,
        .totalSectors = static_cast<int>(m_layers.size()),
        .exploredSectors = count(m_layers, [](const Combat& visited, const std::string& layer) {
            return visited.ledger.visitedLayers.contains(layer);
        }),
        .totalCaptives = m_captive ? 1 : 0,
        .freedCaptives = m_captive && combat.ledger.captiveFreed ? 1 : 0,
        .neededRecording = nextRecording(combat) ? recording(nextRecording(combat)->id)->objective : std::string()
    };
}

int Mission::remainingNodes(const Combat& combat) const
{
    return static_cast<int>(std::count_if(m_nodes.begin(), m_nodes.end(),
        [&combat](const Node& node) { return !propDestroyed(combat, node.persistenceKey); }));
}

std::string Mission::nodeLayer(const std::string& currentLayer, const Combat& combat) const
{
    std::string layer;
    if (!nodesKnown(combat)) {
        return layer;
    }
    for (const auto& node : m_nodes) {
        if (propDestroyed(combat, node.persistenceKey)) {
            continue;
        }
        if (node.layerId == currentLayer) {
            return currentLayer;
        }
        if (layer.empty()) {
            layer = node.layerId;
        }
    }
    return layer;
}

GoalState Mission::goalState(const std::string& layer, int row, int column,
    const PlayerKit& kit, const Combat& combat) const
{
    if (!m_goal.configured || layer != m_goal.layerId || column != m_goal.column
        || row < m_goal.row || row >= m_goal.row + m_goal.rows || !kit.opens(m_goal.requiredKey)) {
        return GoalState::Away;
    }
    return stats(combat).goalOpen() ? GoalState::Reached : GoalState::Locked;
}

std::string Mission::objective(const PlayerKit& kit, const Lifts& lifts, const Combat& combat) const
{
    if (!m_goal.configured) {
        return {};
    }
    if (const auto remaining = remainingNodes(combat); remaining > 0 && nodesKnown(combat)) {
        return "Alien nodes left: " + std::to_string(remaining);
    }
    if (const auto* next = nextRecording(combat)) {
        return recording(next->id)->objective;
    }
    if (m_captive && !combat.ledger.captiveFreed) {
        for (const auto& [key, layer] : m_keyLayers) {
            if (!kit.hasKey(key)) {
                return "Find the " + key + " key";
            }
        }
        return "Free " + m_plan.captiveName;
    }
    if (kit.opens(m_goal.requiredKey) && !m_plan.exitObjective.empty()) {
        return m_plan.exitObjective;
    }
    return kit.opens(m_goal.requiredKey) ? "Reach " + lifts.displayName(m_goal.layerId)
                                         : "Find the " + m_goal.requiredKey + " key";
}
