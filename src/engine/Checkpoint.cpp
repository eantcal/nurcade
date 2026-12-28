// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Checkpoint.h"

#include "Player.h"
#include "SpriteCollection.h"
#include "TextCompare.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

// Changes when the player gains something worth saving.
std::string progressSignature(const PlayerKit& kit, const Arsenal& arsenal, int killedEnemies)
{
    auto keys = kit.keys;
    std::sort(keys.begin(), keys.end());
    std::string signature = "keys:";
    for (const auto& key : keys) {
        signature += key + ",";
    }
    signature += kit.mapUnlocked ? "|map:1" : "|map:0";
    signature += kit.mapShowsActors ? "|actors:1" : "|actors:0";
    signature += kit.mapShowsSupplies ? "|supplies:1" : "|supplies:0";
    signature += kit.flashlight ? "|flashlight:1" : "|flashlight:0";
    signature += "|kills:" + std::to_string(killedEnemies) + "|weapons:";
    for (const auto& weapon : arsenal.entries()) {
        if (weapon.unlocked) {
            signature += lowerCopy(weapon.file) + ",";
        }
    }
    return signature;
}

bool remembered(const std::map<std::string, bool>& states, const std::string& key)
{
    const auto state = states.find(key);
    return state != states.end() && state->second;
}

} // namespace

GameCheckpoint GameCheckpoint::take(const std::string& layerId, const GameProgress& progress)
{
    progress.combat.syncActorStates(progress.sprites);
    progress.combat.syncPropStates();
    const auto& player = progress.player;
    return {
        .valid = true,
        .layerId = layerId,
        .playerX = static_cast<double>(player.getX()),
        .playerY = static_cast<double>(player.getY()),
        .playerAlpha = player.getAlpha(),
        .playerSlope = player.getSlope(),
        .playerCenterProj = player.getCenterProj(),
        .combatStats = progress.life.stats,
        .kit = progress.kit,
        .ledger = progress.combat.ledger,
        .weapons = progress.arsenal.state()
    };
}

GameCheckpoint GameCheckpoint::takeAfterPassage(const std::string& layerId, const GameProgress& progress)
{
    auto checkpoint = take(layerId, progress);
    auto& stats = checkpoint.combatStats;
    stats.health = std::max(stats.health, 0.6 * stats.maxHealth);
    return checkpoint;
}

void GameCheckpoint::restore(const GameProgress& progress, std::size_t guideSprite) const
{
    auto& [player, map, sprites, combat, life, playerKit, arsenal] = progress;
    player.setPos({ playerX, playerY });
    player.setAlpha(playerAlpha);
    player.setSlope(playerSlope);
    player.setCenterProj(playerCenterProj);

    life.stats = combatStats;
    playerKit = kit;
    combat.ledger = ledger;
    map.setDoorKeyring(playerKit.keys);

    for (auto& info : combat.props) {
        info.consumed = remembered(ledger.consumed, info.persistenceKey);
        if (const auto health = ledger.propHealth.find(info.persistenceKey); health != ledger.propHealth.end()) {
            info.explosiveHealth = std::clamp(health->second, 0.0, std::max(1.0, info.explosiveHitPoints));
        }
        info.explosionActive = false;
        if (auto* sprite = sprites.get(info.spriteIndex)) {
            // Portals show their passages, and the actors that came through have a state of their own.
            sprite->visible = (!info.consumed || info.carrier) && info.portal.empty() && info.spriteIndex != guideSprite;
            sprite->weaponTaken = info.consumed && info.carrier;
        }
        if (auto* explosion = sprites.get(info.explosionSpriteIndex)) {
            explosion->visible = false;
        }
        if (auto* destroyed = sprites.get(info.destroyedSpriteIndex)) {
            destroyed->visible = remembered(ledger.exploded, info.persistenceKey);
            destroyed->modelTimeSeconds = std::numeric_limits<double>::infinity();
        }
    }
    for (auto& actor : combat.actors) {
        const auto state = ledger.actors.find(actor.persistenceKey);
        if (auto* sprite = sprites.get(actor.spriteIndex); sprite && state != ledger.actors.end()) {
            combat.applyActorState(actor, *sprite, state->second);
            const auto info = std::find_if(combat.props.begin(), combat.props.end(),
                [&actor](const auto& candidate) { return candidate.spriteIndex == actor.spriteIndex; });
            if (auto* pieces = info != combat.props.end() && info->shatters && actor.dead
                    ? sprites.get(info->destroyedSpriteIndex) : nullptr) {
                sprite->visible = false;
                pieces->visible = true;
            }
        }
    }
    arsenal.restore(weapons);
}

bool SavePoints::update(const Player& player, const WorldMap& map, const SpriteCollection& sprites,
    const Combat& combat, const PlayerKit& kit, const Arsenal& arsenal, int killedEnemies)
{
    const auto reach = (static_cast<double>(map.getCellDx()) + map.getCellDy()) * 0.5 * 0.7;
    const auto nearby = std::find_if(combat.props.begin(), combat.props.end(), [&](const auto& info) {
        const auto* sprite = info.savePoint && !info.consumed ? sprites.get(info.spriteIndex) : nullptr;
        if (!sprite || !sprite->visible) {
            return false;
        }
        const auto dx = sprite->x - player.getX();
        const auto dy = sprite->y - player.getY();
        return std::sqrt(dx * dx + dy * dy) <= reach;
    });
    if (nearby == combat.props.end()) {
        m_prompted.clear();
        cancel();
        return false;
    }

    auto signature = progressSignature(kit, arsenal, killedEnemies);
    const auto saved = m_saved.find(nearby->persistenceKey);
    if (saved != m_saved.end() && saved->second == signature) {
        cancel();
        return false;
    }
    if (nearby->persistenceKey == m_prompted && m_panel.stateSignature == signature) {
        return false;
    }
    m_prompted = nearby->persistenceKey;
    m_panel = { true, nearby->persistenceKey, std::move(signature) };
    return true;
}

void SavePoints::confirm()
{
    m_saved[m_panel.persistenceKey] = m_panel.stateSignature;
    cancel();
}
