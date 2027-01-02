// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Guide.h"

#include "Arsenal.h"
#include "Combat.h"
#include "Lifts.h"
#include "MapHologram.h"
#include "Mission.h"
#include "Pickups.h"
#include "Player.h"
#include "PlayerLife.h"
#include "Sprite.h"
#include "SpriteCollection.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace {

double headingOf(const Player& player)
{
    auto ray = (player.getAlpha() + player.degHalfVisual()) % player.deg360();
    if (ray < 0) {
        ray += player.deg360();
    }
    return static_cast<double>(ray) / player.deg360() * std::numbers::pi * 2.0;
}

// How the robot moves, in cells and seconds.
constexpr double kAcceleration = 14.0;
constexpr double kBraking = 4.0;
constexpr double kResponse = 9.0; // Evens out the speed when the destination moves with the player.
constexpr double kTurnRate = 7.0; // Radians.

// An enemy that can reach the player from close by.
std::optional<WorldMap::Point2d> nearbyThreat(const GuideScene& scene, WorldMap::Point2d player)
{
    for (const auto& actor : scene.combat.actors) {
        const auto* enemy = scene.sprites.get(actor.spriteIndex);
        if (actor.dead || actor.attackDamage <= 0 || !enemy || !enemy->visible) continue;
        const WorldMap::Point2d threat{ enemy->x, enemy->y };
        if (std::hypot(threat.first - player.first, threat.second - player.second) > 2.0 * scene.map.getCellDx()
            || scene.map.blocksAttack(player, threat)) continue;
        return threat;
    }
    return std::nullopt;
}

} // namespace

struct Guide::Target {
    WorldMap::Point2d position;
    std::string label;
    std::string message;
    bool waitForPickup = false;
};

Guide::Guide(std::function<void(const std::string&)> say)
    : m_say(std::move(say))
{
}

bool Guide::isGuide(const SceneLoader::SpriteInstance& instance) noexcept
{
    return instance.name == "mission_guide" && instance.spriteSet == "guide_robot" && !isActorInstance(instance);
}

void Guide::prepare(Sprite& robot, const SceneLoader::PlayerStart* arrival, double cell)
{
    robot.visible = false; // update() shows it once there is room.
    if (arrival) {
        robot.x = arrival->xCell * cell;
        robot.y = arrival->yCell * cell;
    }
    robot.followsGround = true;
    robot.solidBody = true;
    if (robot.collisionRadius <= 0) {
        robot.collisionRadius = robot.scale * 0.43;
    }
}

void Guide::enterLevel(std::size_t spriteIndex)
{
    m_body = {};
    m_body.index = spriteIndex;
    m_projection.picture = {};
}

std::optional<WorldMap::Point2d> Guide::position(const SpriteCollection& sprites) const
{
    const auto* robot = sprites.get(m_body.index);
    return robot && robot->visible ? std::optional(WorldMap::Point2d{ robot->x, robot->y }) : std::nullopt;
}

bool Guide::boarding(const SpriteCollection& sprites) const
{
    const auto here = m_body.lift ? position(sprites) : std::nullopt;
    return here && !m_body.lift->readyToDepart(*here);
}

std::optional<Guide::Target> Guide::target(const GuideScene& scene) const
{
    const auto cell = scene.map.getCellDx();
    const auto center = [cell](int col, int row) {
        return WorldMap::Point2d{ (col + 0.5) * cell, (row + 0.5) * cell };
    };
    for (const auto& item : scene.combat.props) {
        const auto* body = item.carrier && !scene.arsenal.armed() && scene.combat.offersWeapon(item)
            ? scene.sprites.get(item.spriteIndex) : nullptr;
        if (body) {
            const WorldMap::Point2d place{ body->x, body->y };
            if (m_body.unreachable == place) {
                continue; // It lies where the player cannot go.
            }
            return Target{ place, "Take the weapon",
                "Walk over the body to take the weapon.", true };
        }
    }

    const auto nodeLayer = scene.mission.nodeLayer(scene.layer, scene.combat);
    if (nodeLayer == scene.layer) {
        const auto here = scene.player.getPosition();
        const auto distance = [&here](const Sprite& sprite) {
            return std::hypot(sprite.x - here.first, sprite.y - here.second);
        };
        const Sprite* nearest = nullptr;
        bool passage = false;
        for (const auto& item : scene.combat.props) {
            const auto* node = !item.consumed && item.spriteSet == scene.mission.plan().nodeSpriteSet
                ? scene.sprites.get(item.spriteIndex) : nullptr;
            if (node && (!nearest || distance(*node) < distance(*nearest))) {
                nearest = node;
                passage = scene.combat.ledger.openPortals.contains(item.persistenceKey);
            }
        }
        if (nearest) {
            // The robot stays back while the player shoots.
            return Target{ { nearest->x, nearest->y },
                passage ? "Close the passage" : "Destroy the alien node",
                passage ? "A passage in time! Destroy the node."
                        : "Alien node here. Shoot it from afar.",
                distance(*nearest) < 2.5 * cell };
        }
    }

    // In the coastal facility, green unlocks the lab, red the library, blue the vault.
    std::string destination = nodeLayer.empty() ? scene.mission.goal().layerId : nodeLayer;
    const auto* wanted = nodeLayer.empty() ? scene.mission.nextRecording(scene.combat) : nullptr;
    if (wanted) destination = wanted->layerId;
    std::string key;
    // With all nodes down, only the key of the goal itself still matters.
    const bool leaving = !scene.mission.plan().nodeSpriteSet.empty() && nodeLayer.empty()
        && !wanted && scene.kit.opens(scene.mission.goal().requiredKey);
    for (const auto* color : { "green", "red", "blue" }) {
        if (leaving) {
            break;
        }
        const auto found = scene.mission.keyLayers().find(color);
        if (found != scene.mission.keyLayers().end() && !scene.kit.hasKey(color)) {
            key = color;
            destination = found->second;
            break;
        }
    }
    if (wanted && key.empty() && destination == scene.layer) {
        const auto& recording = *scene.mission.recording(wanted->id);
        return Target{ { wanted->xCell * cell, wanted->yCell * scene.map.getCellDy() }, recording.objective,
            recording.hint.empty() ? recording.objective + "." : recording.hint };
    }
    const auto& captive = scene.mission.captive();
    const bool captiveHeld = captive && !scene.combat.ledger.captiveFreed;
    if (captiveHeld && key.empty() && nodeLayer.empty()) {
        destination = captive->layerId;
        if (destination == scene.layer) {
            const auto& name = scene.mission.plan().captiveName;
            return Target{ { captive->xCell * cell, captive->yCell * scene.map.getCellDy() }, "Free " + name,
                "We have every key. Go through the gates and free " + name + "." };
        }
    }
    if (destination == scene.layer) {
        const auto& goal = scene.mission.goal();
        if (key.empty()) {
            if (const auto& exit = scene.mission.plan().exitObjective; !exit.empty()) {
                const auto news = captive ? scene.mission.plan().captiveName + " is with us. "
                    : scene.mission.plan().nodeSpriteSet.empty() ? std::string() : "All nodes are down. ";
                return Target{ center(goal.column, goal.row + goal.rows / 2), exit, news + exit + "." };
            }
            return Target{ center(goal.column, goal.row + goal.rows / 2), "Reach the vault",
                "We made it. Follow me to the vault." };
        }
        for (const auto& item : scene.combat.props) {
            if (item.consumed || !isKeyPickup(item) || item.keyId != key) continue;
            if (const auto* pickup = scene.sprites.get(item.spriteIndex)) {
                return Target{ { pickup->x, pickup->y }, "Find the " + key + " key",
                    "Follow me. I'll show you where the " + key + " key is." };
            }
        }
    }
    if (const auto* passage = scene.lifts.passageFrom(scene.layer)) {
        const auto floor = scene.lifts.displayName(passage->toLayer);
        return Target{ { (passage->column + passage->columns * 0.5) * cell, (passage->row + passage->rows * 0.5) * cell },
            "Escape to " + floor, "This way. It locks behind us." };
    }
    for (const auto& trip : scene.lifts.transitions()) {
        if (trip.fromLayer != scene.layer || trip.toLayer != destination || !trip.hasTriggerCell) continue;
        const auto floor = scene.lifts.displayName(destination);
        std::string message = "Take the lift to " + floor + ".";
        if (scene.layer == "level_roof"
            && scene.map.groundHeightAt(scene.player.getX(), scene.player.getY()) > 0) {
            message = (scene.arsenal.armed() ? "Down the ramp. Watch for guards. "
                                             : "Down the ramp. Knife the guards and take a rifle. ") + message;
        }
        else if (key.empty() && !nodeLayer.empty()) message += " I detect an alien node there.";
        else if (!key.empty()) message += " The " + key + " key is there.";
        else if (captiveHeld) message += " " + scene.mission.plan().captiveName + " is held there.";
        return Target{ center(trip.triggerColumn, trip.triggerRow), "Lift to " + floor, message };
    }
    return std::nullopt;
}

void Guide::say(const std::string& message)
{
    m_say(message);
    m_body.speechDelay = 8.0;
}

bool Guide::remark(const GuideScene& scene)
{
    const double cell = scene.map.getCellDx();
    const auto player = scene.player.getPosition();
    for (const auto& remark : scene.mission.plan().remarks) {
        const WorldMap::Point2d place{ remark.xCell * cell, remark.yCell * cell };
        if (remark.layerId == scene.layer && !m_remarked.contains(remark.text)
            && std::hypot(place.first - player.first, place.second - player.second) <= remark.radiusCells * cell && !scene.map.blocksLineOfSight(player, place)) {
            m_remarked.insert(remark.text);
            say(remark.text);
            return true;
        }
    }
    return false;
}

void Guide::offerTip(const GuideScene& scene)
{
    if (scene.talking || scene.listening || scene.lifts.panel().visible) return;
    if (m_body.speechDelay <= 3 && remark(scene)) return; // More urgent than a tip.
    if (m_body.speechDelay > 0) return;
    if (!m_tips.health && scene.life.stats.health < scene.life.stats.maxHealth - 0.5) {
        m_tips.health = true;
        say("You're hurt. Walk over a first aid kit to restore energy.");
    }
    else if (!m_tips.weapons && scene.arsenal.armed()) {
        m_tips.weapons = true;
        say("Walk over weapons to collect them. Use the number keys to switch weapons.");
    }
    else if (!m_tips.flashlight && !scene.kit.flashlight && std::any_of(scene.combat.props.begin(), scene.combat.props.end(),
                 [](const auto& info) { return isFlashlightPickup(info); })) {
        m_tips.flashlight = true;
        say("It is dark here. Pick up a flashlight from the floor, and press F to switch it.");
    }
    else if (!m_tips.battery && scene.kit.flashlightOn && scene.map.flashlightBatterySeconds() > 0.0) {
        m_tips.battery = true;
        say("Save the battery of your flashlight. And remember that its light draws enemies.");
    }
    else if (!scene.kit.mapUnlocked && !m_tips.map) {
        m_tips.map = true;
        say("Walk up to a computer to unlock the floor map. It appears automatically.");
    }
    else if (scene.kit.mapUnlocked && scene.canProject && !m_projection.wanted && !m_tips.hologram) {
        m_tips.hologram = true;
        say("Press M and I will project the map for you.");
    }
    else if (scene.kit.mapUnlocked && !scene.kit.mapShowsActors && !m_tips.radar) {
        m_tips.radar = true;
        say("Find a second computer to show enemies and keys on the map.");
    }
    else if (scene.kit.mapShowsActors && !scene.kit.mapShowsSupplies && !m_tips.supplies) {
        m_tips.supplies = true;
        say("A third computer will show first aid kits and weapons on the map.");
    }
}

std::optional<GuideLift> Guide::findLift(const GuideScene& scene) const
{
    const auto cell = static_cast<double>(scene.map.getCellDx());
    for (const auto& trip : scene.lifts.transitions()) {
        if (trip.fromLayer != scene.layer || !trip.hasTriggerCell) continue;
        const auto* block = scene.map.blockAtCell(trip.triggerRow, trip.triggerColumn);
        if (!block || !block->door.enabled || block->walls.empty()) continue;
        const auto& faces = block->walls.front().facesEnabled;
        if (std::count(faces.begin(), faces.end(), true) != 1) continue;
        constexpr WorldMap::Point2d normals[] = { {0,-1}, {1,0}, {0,1}, {-1,0} };
        const auto face = std::find(faces.begin(), faces.end(), true) - faces.begin();
        return GuideLift{ { (trip.triggerColumn + 0.5) * cell, (trip.triggerRow + 0.5) * cell },
            normals[face], cell };
    }
    return std::nullopt;
}

std::optional<WorldMap::Point2d> Guide::stageFor(const GuideScene& scene, const Sprite& robot) const
{
    const auto player = scene.player.getPosition();
    const auto heading = headingOf(scene.player);
    const auto cell = static_cast<double>(scene.map.getCellDx());
    for (const double turn : { 0.55, -0.55, 0.45, -0.45, 0.65, -0.65, 0.3, -0.3, 0.8, -0.8, 1.2, -1.2 }) {
        for (const double away : { 1.25, 1.05, 0.85 }) {
            const WorldMap::Point2d spot{ player.first + away * cell * std::cos(heading + turn), player.second + away * cell * std::sin(heading + turn) };
            if (positionFree(scene, robot, spot) && !scene.map.blocksLineOfSight(player, spot)) {
                return spot;
            }
        }
    }
    return std::nullopt;
}

bool Guide::positionFree(const GuideScene& scene, const Sprite& robot, WorldMap::Point2d p) const
{
    const auto& lift = m_body.lift;
    return !(lift && lift->blocks(p, p, robot.collisionRadius))
        && !scene.map.blocksMovement(p, p, robot.collisionRadius, WorldMap::DoorPolicy::GuidePlan)
        && !scene.sprites.bodyBlocksPath(p, p, robot.collisionRadius, &robot);
}

std::optional<WorldMap::Point2d> Guide::liftWaitingSpot(
    const GuideScene& scene, const Sprite& robot, const GuideLift& lift) const
{
    const auto side = (robot.y - lift.center.second) * lift.outward.first
        - (robot.x - lift.center.first) * lift.outward.second;
    const double preferred = side < 0 ? -1 : 1;
    // The vault corridor turns immediately outside the lift.
    for (double forward : { 1.45, 1.0, 1.8, 2.0 }) {
        for (double offset : { preferred, -preferred }) {
            const auto p = lift.outside(forward, 0.85 * offset);
            if (positionFree(scene, robot, p) && !scene.map.blocksMovement(
                lift.outside(forward, 0), p, robot.collisionRadius)) return p;
        }
    }
    return std::nullopt;
}

bool Guide::place(const GuideScene& scene, Sprite& robot, WorldMap::Point2d player)
{
    const auto free = [&](WorldMap::Point2d p) {
        return positionFree(scene, robot, p) && !scene.map.blocksMovement(p, p, robot.collisionRadius);
    };
    const auto& lift = m_body.lift;
    if (lift && lift->contains(player)) {
        const auto preferred = m_body.cabinSide != 0 ? m_body.cabinSide : lift->boardingSide(player, {robot.x, robot.y});
        for (double sign : { preferred, -preferred }) {
            const auto seat = lift->seat(sign);
            if (scene.map.blocksMovement(seat, seat, robot.collisionRadius)
                || scene.sprites.bodyBlocksPath(seat, seat, robot.collisionRadius, &robot)) continue;
            m_body.cabinSide = sign;
            robot.x = seat.first;
            robot.y = seat.second;
            return true;
        }
    }
    if (lift && lift->blocks(player, player, 0)) {
        if (const auto spot = liftWaitingSpot(scene, robot, *lift)) {
            robot.x = spot->first;
            robot.y = spot->second;
            return true;
        }
    }
    // Prefer the authored seat in the ship. Elevator arrivals and restores
    // can put the companion at the player's coordinates.
    if (!free({ robot.x, robot.y })) {
        const auto cell = scene.map.getCellDx();
        for (double radius : { 0.48, 0.75, 1.0 }) {
            for (int i = 0; i < 16; ++i) {
                const auto angle = i * std::numbers::pi / 8;
                WorldMap::Point2d p{ player.first + radius * cell * std::cos(angle),
                    player.second + radius * cell * std::sin(angle) };
                if (!free(p) || scene.map.blocksMovement(player, p, robot.collisionRadius)) continue;
                robot.x = p.first;
                robot.y = p.second;
                return true;
            }
        }
        return false;
    }
    return true;
}

void Guide::update(const GuideScene& scene, double seconds)
{
    auto& guide = m_body;
    if (guide.index == kInvalidSpriteIndex) return;
    auto* robot = scene.sprites.get(guide.index);
    if (!robot) return;
    const auto player = scene.player.getPosition();
    if (!robot->visible) {
        guide.lift = findLift(scene);
        if (!place(scene, *robot, player)) return;
        robot->visible = true;
        guide.cooldown = 0;
        guide.label.clear();
        guide.yield = GuideYield(scene.map.getCellDx());
        guide.velocity = {};
        guide.travelling = false;
        robot->facingRadians = std::atan2(player.second - robot->y, player.first - robot->x);
    }
    robot->thrust = 0;
    guide.yield.observe(player, seconds);
    const WorldMap::Point2d here{ robot->x, robot->y };
    const auto cell = scene.map.getCellDx();
    const auto distance = [](auto a, auto b) { return std::hypot(a.first - b.first, a.second - b.second); };
    // Once the player has entered, follow along the side, then wait for
    // them to leave first. The ordinary route reserves the entire doorway.
    const auto* cabin = guide.lift ? &*guide.lift : nullptr;
    const bool aboard = cabin && cabin->contains(player);
    if (aboard && !guide.cabinSide) {
        guide.cabinSide = cabin->boardingSide(player, here);
        guide.cooldown = 0;
    }
    if (!aboard && guide.cabinSide && (!cabin || !cabin->blocks(here, here, robot->collisionRadius))) {
        guide.cabinSide = 0;
        guide.cooldown = 0;
    }
    guide.speechDelay -= seconds;
    guide.cooldown -= seconds;
    const bool refreshRoute = guide.cooldown <= 0.0;
    if (refreshRoute) {
        guide.cooldown = 0.05;
        guide.path.clear();
        const bool reading = m_recording.active();
        auto goal = target(scene);
        if (reading) {
            // It stands before the player and stays, so that the picture is in sight.
            if (!guide.stage || distance(*guide.stage, player) > 2.2 * cell) guide.stage = stageFor(scene, *robot);
            goal = Target{ guide.stage.value_or(player), "Listen to the recording", {}, guide.stage ? distance(here, *guide.stage) < 0.15 * cell
                : distance(here, player) > 0.75 * cell && distance(here, player) < 1.9 * cell && !scene.map.blocksLineOfSight(player, here) };
        }
        else {
            guide.stage.reset();
        }
        if (!goal) {
            guide.label.clear();
            guide.route.clear();
            guide.next = here;
            guide.velocity = {};
            return;
        }
        const bool changed = goal->label != guide.label && !scene.listening;
        if (changed) {
            guide.label = goal->label;
            if (!reading) say(goal->message);
        }
        else if (reading) {
            guide.speechDelay = 2.0;
        }
        else {
            offerTip(scene);
        }
        if (changed || distance(guide.lastPlayer, player) > 0.12 * cell || distance(guide.destination, goal->position) > 0.12 * cell) {
            guide.lastPlayer = player;
            guide.destination = goal->position;
            guide.route = guideRoute(scene.map, player, goal->position);
            if (guide.route.empty() && goal->waitForPickup) {
                guide.unreachable = goal->position;
                guide.cooldown = 0.0;
            }
            guide.turn = guide.route.empty() ? std::nullopt : std::optional{ guide.route.front() };
        }
        // Lead by at most a few steps. Rejoin the player if they take a detour.
        auto lead = reading ? guide.stage.value_or(player) : player;
        if (!(reading && guide.stage) && guide.turn && distance(here, player) < 2.5 * cell) {
            // Go past the next turn when the player can still see the guide there.
            auto from = player;
            auto left = 1.4 * cell;
            WorldMap::Point2d across{};
            for (const auto& corner : guide.route) {
                const auto length = distance(from, corner);
                if (length <= 0) continue;
                const auto fraction = std::min(1.0, left / length);
                const WorldMap::Point2d ahead{ from.first + fraction * (corner.first - from.first),
                    from.second + fraction * (corner.second - from.second) };
                if (from != player && scene.map.blocksLineOfSight(player, ahead)) break;
                lead = ahead;
                across = { -(corner.second - from.second) / length, (corner.first - from.first) / length };
                from = corner;
                left -= length;
                if (left <= 0) break;
            }
            // Walk along one side, so the way ahead stays free.
            const auto side = (here.first - lead.first) * across.first + (here.second - lead.second) * across.second < 0 ? -1.0 : 1.0;
            for (const double sign : { side, -side }) {
                const WorldMap::Point2d lane{ lead.first + sign * 0.22 * cell * across.first, lead.second + sign * 0.22 * cell * across.second };
                if (!positionFree(scene, *robot, lane) || scene.map.blocksMovement(lead, lane,
                    robot->collisionRadius, WorldMap::DoorPolicy::GuidePlan)) continue;
                lead = lane;
                break;
            }
        }
        // The HUD still points into the cabin. Only the robot waits outside.
        const auto* lift = guide.lift ? &*guide.lift : nullptr;
        const bool approachingLift = lift && goal->position == lift->center
            && distance(player, lift->center) < 2.8 * cell;
        if (!reading && !goal->waitForPickup && !approachingLift && distance(lead, goal->position) < 0.4 * cell) {
            const auto heading = std::atan2(lead.second - player.second, lead.first - player.first);
            for (double offset : { std::numbers::pi / 2, -std::numbers::pi / 2, 0.0, std::numbers::pi }) {
                const WorldMap::Point2d side{ goal->position.first + 0.42 * cell * std::cos(heading + offset),
                    goal->position.second + 0.42 * cell * std::sin(heading + offset) };
                if (scene.map.blocksMovement(goal->position, side, robot->collisionRadius)
                    || scene.sprites.bodyBlocksPath(side, side, robot->collisionRadius, robot)) continue;
                lead = side;
                break;
            }
        }
        if (guide.cabinSide) {
            guide.next = here; // The boarding waypoints below replace ordinary routing.
        }
        else if (goal->waitForPickup) {
            guide.next = here; // Leave the weapon visible on the cabin floor.
        }
        else {
            // Yield the lane to approaching enemies. The guide is never a combat target.
            if (const auto threat = nearbyThreat(scene, player)) {
                const auto heading = std::atan2(threat->second - player.second, threat->first - player.first);
                const auto lateral = (here.second - player.second) * std::cos(heading)
                    - (here.first - player.first) * std::sin(heading);
                const auto side = lateral < 0 ? -1.0 : 1.0;
                for (double sign : { side, -side }) {
                    const WorldMap::Point2d perch{ player.first - sign * 0.52 * cell * std::sin(heading),
                        player.second + sign * 0.52 * cell * std::cos(heading) };
                    if (scene.map.blocksMovement(player, perch, robot->collisionRadius)
                        || scene.sprites.bodyBlocksPath(here, perch, robot->collisionRadius, robot)) continue;
                    lead = perch;
                    break;
                }
            }
            if (lift && (approachingLift || lift->blocks(lead, lead, robot->collisionRadius))) {
                lead = liftWaitingSpot(scene, *robot, *lift).value_or(here);
            }
            // A player waypoint near a jamb may be outside the guide's narrower lane.
            if (!positionFree(scene, *robot, lead)) {
                const auto original = lead;
                lead = here;
                for (double step : { 0.15, 0.3, 0.45 }) {
                    for (int i = 0; i < 8; ++i) {
                        const auto angle = i * std::numbers::pi / 4;
                        const WorldMap::Point2d p{ original.first + cell * step * std::cos(angle),
                            original.second + cell * step * std::sin(angle) };
                        if (!positionFree(scene, *robot, p)) continue;
                        lead = p;
                        break;
                    }
                    if (lead != here) break;
                }
            }
            // Do not squeeze in beside a player who stands at the destination.
            if (guide.yield.inTheWay(lead, robot->collisionRadius) && distance(here, player) < 1.3 * cell
                && !guide.yield.inTheWay(here, robot->collisionRadius)) lead = here;
            guide.behind = distance(here, lead);
            const auto path = guideRoute(scene.map, here, lead, robot->collisionRadius, lift);
            guide.next = path.empty() ? here : path.front();
            guide.path = path;
        }
    }
    if (cabin && guide.cabinSide) {
        const auto lane = GuideLift::laneOffset * guide.cabinSide;
        const auto forward = cabin->forward(here);
        if (aboard) {
            if (forward > 1.65 || std::abs(cabin->side(here)) > 1.4) {
                if (refreshRoute) {
                    const auto route = guideRoute(scene.map, here, cabin->outside(1.0, lane));
                    guide.next = route.empty() ? here : route.front();
                }
            }
            else if (forward > 0.85 && std::abs(cabin->side(here) - lane) > 0.05) {
                guide.next = cabin->outside(0.9, lane);
            }
            else {
                // Any corner will do. Change it when the player needs the space.
                auto best = guide.yield.clearance(cabin->seat(guide.cabinSide, guide.cabinDepth)) + 0.05 * cell;
                for (const double side : { guide.cabinSide, -guide.cabinSide }) {
                    for (const double depth : { GuideLift::seatDepth, -GuideLift::seatDepth }) {
                        const auto corner = cabin->seat(side, depth);
                        const auto room = guide.yield.clearance(corner);
                        if (room <= best || scene.map.blocksMovement(corner, corner, robot->collisionRadius)) continue;
                        best = room;
                        guide.cabinSide = side;
                        guide.cabinDepth = depth;
                    }
                }
                guide.next = cabin->seat(guide.cabinSide, guide.cabinDepth);
            }
        }
        else if (forward < 0.88) {
            guide.next = cabin->outside(0.95, lane);
        }
        else if (const auto spot = liftWaitingSpot(scene, *robot, *cabin)) {
            guide.next = *spot;
        }
        else guide.next = cabin->outside(1.45, lane);
    }
    const auto radius = robot->collisionRadius;
    const bool inLiftLane = guide.lift && guide.lift->blocks(here, here, radius);
    const auto bodyBetween = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
        return scene.sprites.bodyBlocksPath(from, to, radius, robot, false);
    };
    const auto wallBetween = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
        if (scene.map.blocksMovement(from, to, radius)) return true;
        return !guide.cabinSide && ((guide.lift && !inLiftLane && guide.lift->blocks(from, to, radius))
            || scene.map.blocksMovement(from, to, radius, WorldMap::DoorPolicy::GuideStep));
    };
    const auto open = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
        return !wallBetween(from, to) && !bodyBetween(from, to);
    };

    // Step back or aside when the player walks up to the guide.
    auto next = guide.next;
    guide.hold -= seconds;
    if (guide.cabinSide) guide.aside.reset();
    else {
        const auto arrived = [&] { return distance(here, *guide.aside) < 0.035 * cell; };
        if (guide.yield.inTheWay(here, radius)) {
            // Finish a step that still helps, instead of hesitating in front of a player who turns.
            if (!guide.aside || arrived() || !open(here, *guide.aside)
                || guide.yield.clearance(*guide.aside) < guide.yield.clearance(here) + 0.1 * cell) {
                guide.aside = guide.yield.retreat(here, open);
            }
            // Wait for a player who stands still. Overtake one who walks on.
            guide.hold = guide.yield.playerSpeed() > 0.8 * cell ? 0.2 : 0.8;
        }
        else if (guide.aside && (arrived() || !open(here, *guide.aside))) guide.aside.reset();
        if (guide.aside) next = *guide.aside;
        else if (guide.hold > 0 && distance(here, player) < 0.9 * cell) next = here;
    }

    // Turn toward the next waypoint but one as soon as the way there is free.
    auto& path = guide.path;
    const bool onRoute = !path.empty() && !guide.cabinSide && next == guide.next && next == path.front();
    while (onRoute && path.size() > 1 && open(here, path[1])) {
        path.erase(path.begin());
        guide.next = next = path.front();
    }
    auto remaining = distance(here, next);
    if (onRoute) {
        for (std::size_t i = 1; i < path.size(); ++i) remaining += distance(path[i - 1], path[i]);
    }

    // Small corrections can wait, unless the place matters.
    const auto pace = std::hypot(guide.velocity.first, guide.velocity.second);
    const bool precise = guide.cabinSide || guide.aside;
    const bool walking = remaining > (precise || pace > 0.05 * cell ? 0.035 : 0.12) * cell;
    // The next turn of a longer way. Do not stop there until the regular refresh.
    if (!walking && !guide.aside && guide.hold <= 0 && guide.behind > 0.12 * cell && guide.cooldown < 0.02) guide.cooldown = 0;

    const auto crowds = [&](WorldMap::Point2d to) {
        return !guide.aside && !guide.cabinSide && guide.yield.inTheWay(to, radius)
            && guide.yield.clearance(to) < guide.yield.clearance(here);
    };
    WorldMap::Point2d wanted{};
    if (walking) {
        const auto heading = std::atan2(next.second - here.second, next.first - here.first);
        const auto ahead = [&](double turn, double reach) {
            return WorldMap::Point2d{ here.first + reach * std::cos(heading + turn), here.second + reach * std::sin(heading + turn) };
        };
        // Look a little ahead. Only go around the player and moving bodies, and slow down before a closed door.
        auto reach = std::min(distance(here, next), 0.25 * cell);
        std::optional<double> turn;
        for (int attempt = 0; attempt < 4 && !turn; ++attempt) {
            const auto to = ahead(0, reach);
            if (open(here, to) && !crowds(to)) turn = 0;
            else if (bodyBetween(here, to) || crowds(to)) break;
            else reach *= 0.4;
        }
        const bool closed = !turn && !bodyBetween(here, ahead(0, reach)) && !crowds(ahead(0, reach));
        for (const double side : { std::numbers::pi / 6, std::numbers::pi / 3, std::numbers::pi / 2 }) {
            if (turn || closed) break;
            const auto to = ahead(guide.detour * side, reach);
            if (open(here, to) && !crowds(to)) turn = guide.detour * side;
        }
        if (turn || closed) guide.stuckSeconds = 0;
        else if ((guide.stuckSeconds += seconds) > 0.5) {
            guide.stuckSeconds = 0;
            guide.detour = -guide.detour;
        }
        if (turn) {
            // Keep up with the player, also when they run, and brake in time for the end of the way.
            const auto fastest = std::clamp(std::max(3.0 * guide.behind,
                1.3 * guide.yield.playerSpeed() + (guide.aside ? 1.5 * cell : 0.0)), 2.5 * cell, 7.0 * cell);
            const auto room = reach < 0.2 * cell && distance(here, next) > reach ? reach : remaining;
            const auto company = precise ? 0.0 : guide.yield.playerSpeed() * std::min(1.0, room / (0.2 * cell));
            const auto speed = std::min(fastest, company + std::sqrt(2 * kBraking * cell * room));
            wanted = { speed * std::cos(heading + *turn), speed * std::sin(heading + *turn) };
        }
    }

    // The robot has weight: it gathers speed, slows down and turns gradually.
    const WorldMap::Point2d change{ wanted.first - guide.velocity.first, wanted.second - guide.velocity.second };
    const auto effort = guide.aside ? 3.5 : 1.0;
    const auto share = std::min({ 1.0, effort * kResponse * seconds,
        effort * kAcceleration * cell * seconds / std::max(std::hypot(change.first, change.second), 1e-9) });
    guide.velocity.first += share * change.first;
    guide.velocity.second += share * change.second;
    const auto move = [&](WorldMap::Point2d velocity) {
        const WorldMap::Point2d to{ here.first + velocity.first * seconds, here.second + velocity.second * seconds };
        if (!open(here, to) || crowds(to)) return false;
        guide.velocity = velocity;
        robot->x = to.first;
        robot->y = to.second;
        return true;
    };
    // Slide along what it touches on the outside of a turn.
    const auto drift = guide.velocity;
    if (!move(drift) && !move({ drift.first, 0 }) && !move({ 0, drift.second }) && !move(wanted)) guide.velocity = {};

    const auto speed = std::hypot(guide.velocity.first, guide.velocity.second);
    guide.travelling = speed > (guide.travelling ? 0.3 : 0.8) * cell;
    robot->thrust = std::min(1.0, speed / (1.5 * cell));
    robot->setAnimationOrFallback(guide.travelling ? "walk" : "idle", "idle");
    const auto facing = guide.travelling && !guide.aside
        ? std::atan2(guide.velocity.second, guide.velocity.first)
        : std::atan2(player.second - robot->y, player.first - robot->x);
    const auto turn = std::remainder(facing - robot->facingRadians, 2 * std::numbers::pi);
    robot->facingRadians += std::clamp(turn * std::min(1.0, 9.0 * seconds), -kTurnRate * seconds, kTurnRate * seconds);
}

void Guide::play(const Recording& recording, std::size_t driveSprite)
{
    m_recording.start(recording);
    m_recordingWait = 0;
    m_drive = { driveSprite };
    m_body.cooldown = 0;
    if (!recording.found.empty()) m_say(recording.found);
}

void Guide::stopPlaying() noexcept
{
    m_recording.stop();
    m_drive = {};
}

bool Guide::insertDrive(const GuideScene& scene, double seconds)
{
    auto* drive = scene.sprites.get(m_drive.sprite);
    if (!drive) return false;
    const auto* robot = scene.sprites.get(m_body.index);
    if (!robot || !robot->visible) {
        drive->visible = false;
        m_drive = {};
        return false;
    }
    constexpr double flight = 1.3;
    const auto cell = static_cast<double>(scene.map.getCellDx());
    if (m_drive.seconds == 0) {
        // From the hand of the player.
        const auto heading = headingOf(scene.player);
        const auto [x, y] = scene.player.getPosition();
        m_drive.from = { x + 0.42 * cell * std::cos(heading), y + 0.42 * cell * std::sin(heading) };
        m_drive.height = scene.map.groundHeightAt(x, y) + 0.42 * cell;
        drive->visible = true;
        drive->solidBody = false;
        drive->followsGround = false;
    }
    m_drive.seconds += seconds;
    // It waits in front of the player until the robot is near.
    const auto far = std::hypot(robot->x - m_drive.from.first, robot->y - m_drive.from.second) > 2.2 * cell;
    if (far && m_drive.seconds < 6.0 && m_drive.seconds > 0.35) m_drive.seconds = std::max(0.3, m_drive.seconds - seconds);
    const auto t = std::clamp((m_drive.seconds - 0.35) / flight, 0.0, 1.0);
    const auto ease = t * t * (3 - 2 * t);
    const auto top = scene.map.groundHeightAt(robot->x, robot->y) + robot->verticalOffset + 0.55 * robot->scale;
    drive->x = m_drive.from.first + ease * (robot->x - m_drive.from.first);
    drive->y = m_drive.from.second + ease * (robot->y - m_drive.from.second);
    drive->verticalOffset = m_drive.height + ease * (top - m_drive.height) + 0.10 * cell * std::sin(t * std::numbers::pi);
    if (t < 1) return true;
    drive->visible = false;
    m_drive = {};
    return false;
}

void Guide::advanceRecording(const GuideScene& scene, double seconds)
{
    if (!m_recording.active() || insertDrive(scene, seconds) || !scene.life.alive()) return;
    // The words wait for the picture, but not forever.
    const auto* robot = scene.sprites.get(m_body.index);
    if (robot && scene.tools && scene.canProject && m_recording.showing() && m_projection.picture.opacity < 0.5 && m_recordingWait < 6.0) {
        m_recordingWait += seconds;
        return;
    }
    m_recordingWait = std::max(0.0, m_recordingWait - 0.25 * seconds);
    if (const auto words = m_recording.advance(seconds); !words.empty()) say(words);
}

// The map opens above the guide once a computer has unlocked it. A recording takes its place.
void Guide::updateProjection(const GuideScene& scene, double seconds)
{
    advanceRecording(scene, seconds);
    const bool reading = m_recording.showing() && scene.tools && m_drive.sprite == kInvalidSpriteIndex;
    auto& projection = m_projection;
    auto& picture = projection.picture;
    const auto* robot = scene.sprites.get(m_body.index);
    if (!robot) {
        picture = {};
        return;
    }
    const auto cell = static_cast<double>(scene.map.getCellDx());
    const auto player = scene.player.getPosition();
    const WorldMap::Point2d here{ robot->x, robot->y };
    const auto dx = here.first - player.first, dy = here.second - player.second;
    const auto away = std::hypot(dx, dy) / cell;
    const bool shows = (reading || (projection.wanted && scene.kit.mapUnlocked)) && scene.canProject && robot->visible && scene.life.alive()
        && !scene.lifts.ride() && away > 0.25 && away < 3.5
        && !scene.map.blocksLineOfSight(player, here) && !nearbyThreat(scene, player);
    // A corner or a step aside does not make it flicker.
    projection.steadySeconds = std::clamp(projection.steadySeconds + (shows ? seconds : -seconds), 0.0, 0.5);
    const bool opening = shows ? projection.steadySeconds > 0.2 : (reading || projection.wanted) && projection.steadySeconds > 0;
    picture.opacity = std::clamp(picture.opacity + (opening ? 3.0 : -5.0) * seconds, 0.0, 1.0);
    if (picture.opacity <= 0) {
        picture.image = nullptr;
        projection.repaint = 0;
        return;
    }

    const auto heading = headingOf(scene.player);
    const WorldMap::Point2d right{ -std::sin(heading), std::cos(heading) };
    // Smaller when it is close. It opens upward from the lens.
    // Words need more room than a map.
    const auto width = (reading ? std::clamp(0.62 * away, 0.4, 0.95) : std::clamp(0.4 * away, 0.2, 0.5)) * cell
        * (0.3 + 0.7 * picture.opacity);
    // Beside a wall, the picture moves toward the middle of the room.
    const auto fits = [&](double shift) {
        for (const double edge : { -0.5, 0.5 }) {
            const auto offset = shift * cell + edge * width;
            if (scene.map.blocksMovement(here, { here.first + offset * right.first, here.second + offset * right.second }, 0.02 * cell))
                return false;
        }
        return true;
    };
    double shift = 0;
    for (const double candidate : { 0.0, 0.07, -0.07, 0.14, -0.14, 0.2, -0.2 }) {
        if (!fits(candidate)) continue;
        shift = candidate;
        break;
    }
    projection.shift += (shift - projection.shift) * std::min(1.0, 8 * seconds);
    picture.x = here.first + projection.shift * cell * right.first;
    picture.y = here.second + projection.shift * cell * right.second;
    picture.width = width;
    picture.height = reading ? width * kRecordingHeight / kRecordingWidth : width * kHologramHeight / kHologramWidth;
    picture.bottom = scene.map.groundHeightAt(here.first, here.second) + robot->verticalOffset + 0.8 * robot->scale;
    if (reading) {
        // All of the page is in sight, also when the robot floats above a table.
        const auto eye = scene.map.groundHeightAt(player.first, player.second) + scene.map.getCellDy() * scene.player.getCenterProj();
        picture.bottom = std::min(picture.bottom, eye + 0.42 * away * cell - picture.height);
    }

    const auto angle = std::remainder(std::atan2(dy, dx) - heading, 2 * std::numbers::pi);
    projection.lookedAway = std::abs(angle) < 0.5 ? 0 : projection.lookedAway + seconds;

    projection.clock += seconds;
    projection.repaint -= seconds;
    if (projection.repaint <= 0) {
        projection.repaint = 1.0 / 20;
        if (reading) m_recording.paint(projection.image, *scene.tools);
        else paintMapHologram(projection.image, { scene.map, scene.player, scene.sprites, scene.combat, scene.kit, scene.lifts, scene.layer }, m_body.route, projection.clock);
    }
    picture.image = &projection.image;
}

void Guide::toggleProjection() noexcept
{
    m_projection.wanted = !m_projection.wanted;
    m_tips.hologram = true;
}

// The corner map returns while the player fights or looks elsewhere.
bool Guide::mapIsProjected() const noexcept
{
    const auto& picture = m_projection.picture;
    return picture.image && picture.opacity > 0.5 && m_projection.lookedAway < 0.25;
}

std::string Guide::direction(const Player& player, const WorldMap& map) const
{
    if (!m_body.turn) return "Route blocked";
    const auto [x, y] = player.getPosition();
    const auto [tx, ty] = *m_body.turn;
    if (std::hypot(tx - x, ty - y) < 0.32 * map.getCellDx()) return "Here";
    const auto heading = headingOf(player);
    const auto angle = std::remainder(std::atan2(ty - y, tx - x) - heading, 2 * std::numbers::pi);
    if (std::abs(angle) > 2.5) return "Turn around";
    if (std::abs(angle) < 0.35) return "Straight ahead";
    return angle > 0 ? "Turn right" : "Turn left";
}
