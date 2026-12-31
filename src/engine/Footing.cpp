// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#include "Footing.h"

#include "Combat.h"
#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "TextCompare.h"

#include <algorithm>
#include <cmath>

namespace {

// How close the player must be to stand on it, in cells. Zero for everything else.
double standingRadius(const RuntimeSpriteInfo& info)
{
    for (const auto* name : { "supply_crate", "toolbox" }) {
        if (containsIgnoreCase(info.spriteSet, name) || containsIgnoreCase(info.name, name)) return 0.58;
    }
    return isAmmoPickup(info) ? 0.3 : 0.0;
}

} // namespace

void softenStep(Player& player, const WorldMap& map, WorldMap::Point2d previous)
{
    const auto [x, y] = player.getPosition();
    const auto cell = static_cast<double>(map.getCellDy());
    const auto drop = (map.groundHeightAt(previous.first, previous.second) - map.groundHeightAt(x, y)) / cell;
    // A slope is smooth already. A long way is a change of place, not a step.
    if (std::abs(drop) < 1.0 / 32 || std::hypot(x - previous.first, y - previous.second) > 0.5 * cell) return;
    player.setCenterProj(player.getCenterProj() + drop);
}

void easeViewHeight(Player& player, const WorldMap& map, const SpriteCollection& sprites, const Combat& combat)
{
    const auto [x, y] = player.getPosition();
    const auto cell = (map.getCellDx() + static_cast<double>(map.getCellDy())) * 0.5;
    const bool raised = std::any_of(combat.props.begin(), combat.props.end(), [&](const auto& info) {
        const auto* sprite = info.consumed ? nullptr : sprites.get(info.spriteIndex);
        return sprite && sprite->visible
            && std::hypot(sprite->x - x, sprite->y - y) < standingRadius(info) * cell;
    });
    const bool onRemains = std::any_of(map.crushables().begin(), map.crushables().end(), [&](const auto& object) {
        return object.seconds && map.standsOn(object, { x, y }, 0.0);
    });
    const auto current = player.getCenterProj();
    player.setCenterProj(current + ((raised ? 0.64 : onRemains ? 0.53 : 0.5) - current) * 0.28);
}
