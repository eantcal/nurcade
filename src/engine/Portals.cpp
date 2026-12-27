// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Portals.h"

#include "ActorTactics.h"
#include "Combat.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kOpeningSeconds = 0.9;
constexpr double kClosingSeconds = 0.35;
constexpr double kArrivalSeconds = 0.6;

} // namespace

void Portals::update(const ActorScene& scene, Combat& combat, double deltaSeconds)
{
    for (const auto& source : combat.props) {
        const auto uses = [&source](const RuntimeSpriteInfo& info) {
            return !info.portal.empty() && info.portal == source.name;
        };
        if (std::none_of(combat.props.begin(), combat.props.end(), uses)) {
            continue;
        }
        const bool intact = !source.consumed;
        if (intact && !combat.ledger.openPortals.contains(source.persistenceKey) && noticed(scene, source)) {
            open(scene, combat, source);
        }
        const bool isOpen = intact && combat.ledger.openPortals.contains(source.persistenceKey);

        for (const auto& info : combat.props) {
            auto* sprite = uses(info) ? scene.sprites.get(info.spriteIndex) : nullptr;
            if (!sprite) {
                continue;
            }
            const bool isPassage = std::none_of(combat.actors.begin(), combat.actors.end(),
                [&info](const SpriteActor& actor) { return actor.spriteIndex == info.spriteIndex; });
            if (!isPassage) {
                sprite->growth = (std::min)(1.0, sprite->growth + deltaSeconds / kArrivalSeconds);
                continue;
            }
            sprite->growth = std::clamp(
                sprite->growth + (isOpen ? deltaSeconds / kOpeningSeconds : -deltaSeconds / kClosingSeconds), 0.0, 1.0);
            sprite->visible = sprite->growth > 0.0;
        }

        if (isOpen) {
            auto& countdown = m_countdowns.try_emplace(source.name, kFirstArrivalSeconds).first->second;
            countdown -= deltaSeconds;
            if (countdown <= 0.0 && admitNext(scene, combat, source.name)) {
                countdown = kNextArrivalSeconds;
            }
        }
    }
}

bool Portals::noticed(const ActorScene& scene, const RuntimeSpriteInfo& source) const
{
    if (source.explosiveHealth < source.explosiveHitPoints) {
        return true;
    }
    const auto* sprite = scene.sprites.get(source.spriteIndex);
    if (!sprite) {
        return false;
    }
    const WorldMap::Point2d player{ scene.player.getX(), scene.player.getY() };
    const WorldMap::Point2d place{ sprite->x, sprite->y };
    return std::hypot(place.first - player.first, place.second - player.second) <= kNoticeCells * scene.map.getCellDx()
        && !scene.map.blocksAttack(player, place);
}

void Portals::open(const ActorScene& scene, Combat& combat, const RuntimeSpriteInfo& source)
{
    combat.ledger.openPortals.insert(source.persistenceKey);
    for (const auto& info : combat.props) {
        const auto* sprite = info.portal == source.name ? scene.sprites.get(info.spriteIndex) : nullptr;
        if (sprite && combat.sounds().playEvent(scene, *sprite, "open", {}, ActorSounds::Kind::Shot)) {
            return;
        }
    }
}

bool Portals::admitNext(const ActorScene& scene, Combat& combat, const std::string& source) const
{
    for (const auto& info : combat.props) {
        if (info.portal != source) {
            continue;
        }
        const auto actor = std::find_if(combat.actors.begin(), combat.actors.end(),
            [&info](const SpriteActor& candidate) { return candidate.spriteIndex == info.spriteIndex; });
        auto* sprite = scene.sprites.get(info.spriteIndex);
        if (actor == combat.actors.end() || actor->dead || !sprite || sprite->visible) {
            continue;
        }
        const SpriteCollection::Point place{ sprite->x, sprite->y };
        if (scene.sprites.bodyBlocksPath(place, place, sprite->collisionRadius, sprite)) {
            return false; // Somebody still stands in the way.
        }
        sprite->visible = true;
        sprite->growth = 0.0;
        actorTactics::alert(*actor, { static_cast<double>(scene.player.getX()), static_cast<double>(scene.player.getY()) });
        actor->mind.pauseSeconds = kArrivalSeconds;
        return true;
    }
    return false;
}
