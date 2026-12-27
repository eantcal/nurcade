// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Combat.h"

#include "Pickups.h"
#include "Player.h"
#include "SpriteCollection.h"
#include "TextCompare.h"
#include "ViewWeapon.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <utility>

namespace {

constexpr double kPi = std::numbers::pi;
constexpr const char* kExplosionSound = "effects/explosions/cannon1.ogg";
constexpr const char* kMeleeAttackSound = "effects/enemies/punch1.ogg";
constexpr double kNoiseAlertSeconds = 6.0;
constexpr double kNoiseRadiusMultiplier = 2.75;
constexpr double kNoiseExtraRadiusCells = 6.0;
constexpr double kNoiseMinimumRadiusCells = 8.0;
constexpr double kNoiseMaximumRadiusCells = 24.0;
constexpr double kNoiseTacticalRadiusCells = 9.0; // Beyond it a shot does not draw an enemy that plans its way.
// Share of a sprite's size that shots can hit when its collision radius is smaller.
constexpr double kActorHitShare = 0.22;
constexpr double kPropHitShare = 0.28;

double averageCellSize(const WorldMap& map) noexcept
{
    return (static_cast<double>(map.getCellDx()) + static_cast<double>(map.getCellDy())) * 0.5;
}

double hitRadius(const Sprite& sprite, double share) noexcept
{
    return (std::max)(sprite.collisionRadius, sprite.scale * share);
}

bool canBeHurt(const SpriteActor& actor) noexcept
{
    return !actor.dead && actor.maxHealth > 0.0 && actor.health > 0.0;
}

bool canBeBroken(const RuntimeSpriteInfo& info) noexcept
{
    return info.breakable() && !info.consumed && !info.explosionActive;
}

double normalizeAngle(double radians) noexcept
{
    while (radians <= -kPi) {
        radians += kPi * 2.0;
    }
    while (radians > kPi) {
        radians -= kPi * 2.0;
    }
    return radians;
}

double cameraRadians(const Player& player) noexcept
{
    auto ray = (player.getAlpha() + player.degHalfVisual()) % player.deg360();
    if (ray < 0) {
        ray += player.deg360();
    }
    return static_cast<double>(ray) / static_cast<double>(player.deg360()) * kPi * 2.0;
}

// Infinite when the segment misses the target.
double distanceAlongSegment(
    double originX, double originY, double targetX, double targetY, double endX, double endY, double radius) noexcept
{
    constexpr auto miss = std::numeric_limits<double>::infinity();
    const auto segmentX = endX - originX;
    const auto segmentY = endY - originY;
    const auto length = std::sqrt(segmentX * segmentX + segmentY * segmentY);
    if (length <= 1.0) {
        return miss;
    }
    const auto directionX = segmentX / length;
    const auto directionY = segmentY / length;
    const auto relativeX = targetX - originX;
    const auto relativeY = targetY - originY;
    const auto along = relativeX * directionX + relativeY * directionY;
    if (along <= 1.0 || along >= length) {
        return miss;
    }
    const auto offsetX = relativeX - directionX * along;
    const auto offsetY = relativeY - directionY * along;
    radius = (std::max)(1.0, radius);
    return offsetX * offsetX + offsetY * offsetY <= radius * radius ? along : miss;
}

bool seesPlayer(const ActorScene& scene, const SpriteActor& actor, const Sprite& sprite, double range) noexcept
{
    const double playerX = scene.player.getX();
    const double playerY = scene.player.getY();
    const auto dx = playerX - sprite.x;
    const auto dy = playerY - sprite.y;
    const auto distance = std::sqrt(dx * dx + dy * dy);
    if (distance <= 1.0 || distance > range) {
        return false;
    }
    const auto halfFov = (std::max)(1.0, actor.attackFovDegrees) * kPi / 360.0;
    if (std::abs(normalizeAngle(std::atan2(dy, dx) - sprite.facingRadians)) > halfFov) {
        return false;
    }
    // Ranged shots resolve intervening damageable actors separately.
    return !scene.map.blocksAttack({ sprite.x, sprite.y }, { playerX, playerY })
        && (actor.rangedAttack || !scene.sprites.bodyBlocksPath(
            { sprite.x, sprite.y }, { playerX, playerY }, 0.0, &sprite, false));
}

double noiseRadiusCells(const ViewWeapon& weapon, const SpriteActor& actor) noexcept
{
    const auto detection = (std::max)(0.0, actor.detectionRadiusCells);
    const auto base = (std::max)(detection, (std::max)(actor.attackRangeCells, weapon.rangeCells()));
    return std::clamp((std::max)(detection * kNoiseRadiusMultiplier, base + kNoiseExtraRadiusCells),
        kNoiseMinimumRadiusCells, kNoiseMaximumRadiusCells);
}

double animationSeconds(const Sprite& sprite, const std::string& name, double fallback) noexcept
{
    const auto* clip = sprite.animation(name);
    return !clip || clip->frameDurationMs <= 0.0 || clip->frameSets.empty()
        ? fallback
        : (std::max)(0.05, clip->frameDurationMs / 1000.0 * static_cast<double>(clip->frameSets.size()));
}

void showInjury(const SpriteActor& actor, Sprite& sprite) noexcept
{
    sprite.injury = actor.maxHealth > 0.0 ? std::clamp(1.0 - actor.health / actor.maxHealth, 0.0, 1.0) : 0.0;
}

bool remembers(const std::map<std::string, bool>& ledger, const std::string& key)
{
    const auto entry = ledger.find(key);
    return entry != ledger.end() && entry->second;
}

void leavePieces(const Sprite& body, Sprite& pieces)
{
    pieces.x = body.x;
    pieces.y = body.y;
    pieces.facingRadians = body.modelFacingRadians.value_or(body.facingRadians);
    pieces.followsGround = body.followsGround;
    pieces.visible = true;
}

RuntimeSpriteInfo describe(const SceneLoader::SpriteInstance& instance, bool isActor,
    const std::string& worldPath, const std::string& activeLayerId)
{
    RuntimeSpriteInfo info;
    info.name = instance.name;
    info.spriteSet = instance.spriteSet;
    // Pickups defined at world scope remain global. Actors must be scoped
    // to the active floor so damage and death cannot leak between layers.
    info.layerId = instance.layerId.empty() && isActor ? activeLayerId : instance.layerId;
    info.persistenceKey = runtimeSpritePersistenceKey(worldPath, info.layerId, instance);
    info.keyId = keyIdFromSpriteIdentity(info.name, info.spriteSet);
    info.pickupWeapon = instance.pickupWeapon;
    info.portal = instance.portal;
    info.pickupHealth = (std::max)(0.0, instance.pickupHealth);
    info.unlocksMap = instance.unlocksMap;
    info.savePoint = instance.savePoint;
    info.explosive = instance.explosive;

    const bool responds = !instance.damageResponseType.empty()
        || !instance.damageResponseEffectSpriteSet.empty()
        || !instance.damageResponseDestroyedSpriteSet.empty()
        || !instance.damageResponseSound.empty()
        || instance.damageResponseHitPoints > 0.0;
    if (responds) {
        info.damageResponseType = instance.damageResponseType.empty() ? "break" : instance.damageResponseType;
        info.damageEffectAnimation = instance.damageResponseEffectAnimation;
        info.damageEffectSound = instance.damageResponseSound;
    }
    info.explosiveHitPoints = (std::max)(1.0, responds && instance.damageResponseHitPoints > 0.0
        ? instance.damageResponseHitPoints : instance.explosiveHitPoints);
    info.explosiveHealth = info.explosiveHitPoints;
    info.explosionRadiusCells = (std::max)(0.0,
        responds ? instance.damageResponseRadiusCells : instance.explosionRadiusCells);
    info.explosionDamage = (std::max)(0.0,
        responds ? instance.damageResponseDamage : instance.explosionDamage);
    info.explosionScaleCells = (std::max)(0.05,
        responds ? instance.damageResponseEffectScaleCells : instance.explosionScaleCells);
    info.explosionSpriteSet = responds ? instance.damageResponseEffectSpriteSet : instance.explosionSpriteSet;
    info.destroyedSpriteSet = responds ? instance.damageResponseDestroyedSpriteSet : instance.destroyedSpriteSet;
    info.destroyedScaleCells = (std::max)(0.05,
        responds ? instance.damageResponseDestroyedScaleCells : instance.destroyedScaleCells);
    info.blocksPlayer = !isActor && info.breakable();
    info.carrier = isActor && !info.pickupWeapon.empty() && !info.breakable();
    return info;
}

SpriteActor makeActor(const SceneLoader::SpriteInstance& instance, const Sprite& sprite,
    std::size_t spriteIndex, const std::string& persistenceKey)
{
    SpriteActor actor;
    actor.spriteIndex = spriteIndex;
    actor.persistenceKey = persistenceKey;
    actor.homeX = sprite.x;
    actor.homeY = sprite.y;
    actor.hasHomePosition = true;
    actor.chasePlayer = instance.chasePlayer;
    actor.speedCellsPerSecond = instance.speedCellsPerSecond;
    actor.detectionRadiusCells = instance.detectionRadiusCells;
    actor.patrolRadiusCells = instance.patrolRadiusCells;
    actor.engagementHysteresisCells = instance.engagementHysteresisCells;
    actor.patrolCircuit = instance.patrolCircuit;
    actor.stoppingDistanceCells = instance.stoppingDistanceCells;
    actor.collidesWithWorld = !instance.passThroughWalls;
    actor.maxHealth = (std::max)(0.0, instance.maxHealth);
    actor.health = std::clamp(instance.health, 0.0, actor.maxHealth);
    actor.attackDamage = (std::max)(0.0, instance.attackDamage);
    actor.rangedAttack = instance.rangedAttack;
    actor.attackRangeCells = (std::max)(0.0, instance.attackRangeCells);
    actor.attackCooldownSeconds = (std::max)(0.1, instance.attackCooldownSeconds);
    actor.attackFovDegrees = (std::max)(1.0, instance.attackFovDegrees);
    actor.attackBurstShots = (std::max)(1, instance.attackBurstShots);
    actor.attackBurstPauseSeconds = (std::max)(0.1, instance.attackBurstPauseSeconds);
    actor.mind.enabled = actor.chasePlayer && actor.attackDamage > 0.0 && actor.collidesWithWorld;
    actor.mind.homeFacing = sprite.facingRadians;
    actor.mind.random = static_cast<std::uint32_t>(spriteIndex * 2654435761u + 12345u);
    return actor;
}

} // namespace

bool RuntimeSpriteInfo::explodes() const
{
    return explosive
        || equalsIgnoreCase(damageResponseType, "explode")
        || equalsIgnoreCase(damageResponseType, "explosion");
}

bool isActorInstance(const SceneLoader::SpriteInstance& instance) noexcept
{
    return instance.chasePlayer || instance.patrolCircuit || instance.maxHealth > 0.0;
}

std::string runtimeSpritePersistenceKey(
    const std::string& worldPath,
    const std::string& layerId,
    const SceneLoader::SpriteInstance& instance)
{
    const auto key = worldPath + "|" + layerId + "|";
    if (!instance.name.empty()) {
        return key + instance.name;
    }
    char position[96] = {};
    std::snprintf(position, sizeof(position), "@%.3f,%.3f", instance.xCell, instance.yCell);
    return key + instance.spriteSet + position;
}

std::string keyIdFromSpriteIdentity(const std::string& name, const std::string& spriteSet)
{
    for (const auto* text : { &spriteSet, &name }) {
        const auto lower = lowerCopy(*text);
        for (const auto* color : { "green", "blue", "red", "yellow" }) {
            if (lower.find(color) != std::string::npos) {
                return color;
            }
        }
    }
    return {};
}

void Combat::clear()
{
    for (auto& actor : actors) {
        actor.soundStop.request_stop();
        actor.shotStop.request_stop();
    }
    actors.clear();
    props.clear();
    m_portals.clear();
    m_sounds.reset();
}

std::optional<std::size_t> Combat::spawn(
    const SceneLoader::SpriteInstance& instance,
    const SpriteLooks& looks,
    const WorldMap& map,
    SpriteCollection& sprites,
    double cellSize,
    const std::string& worldPath,
    const std::string& activeLayerId)
{
    const auto look = looks.find(instance.spriteSet);
    if (!instance.visible || look == looks.end()) {
        return std::nullopt;
    }

    const auto add = [&](const SpriteLooks::value_type& entry, bool visible, double scaleCells, double radiusCells) {
        Sprite sprite;
        sprite.x = cellSize * instance.xCell;
        sprite.y = cellSize * instance.yCell;
        sprite.scale = cellSize * scaleCells;
        sprite.verticalOffset = cellSize * instance.verticalOffsetCells;
        sprite.facingRadians = instance.facingDegrees * kPi / 180.0;
        sprite.collisionRadius = cellSize * radiusCells;
        sprite.visible = visible;
        sprite.transparentColor = entry.second.transparentColor;
        sprite.frames = entry.second.frames;
        sprite.animations = entry.second.animations;
        sprite.setAnimationOrFallback("idle", "");
        sprite.model = map.spriteModel(entry.first);
        return sprites.add(std::move(sprite));
    };

    const bool isActor = isActorInstance(instance);
    const auto index = add(*look, true, instance.scaleCells, instance.collisionRadiusCells);
    auto info = describe(instance, isActor, worldPath, activeLayerId);
    info.spriteIndex = index;
    if (const auto health = ledger.propHealth.find(info.persistenceKey); health != ledger.propHealth.end()) {
        info.explosiveHealth = std::clamp(health->second, 0.0, info.explosiveHitPoints);
    }

    if (info.breakable()) {
        if (const auto effect = looks.find(info.explosionSpriteSet); effect != looks.end()) {
            info.explosionSpriteIndex = add(*effect, false, info.explosionScaleCells, 0.0);
        }
        if (const auto remains = looks.find(info.destroyedSpriteSet); remains != looks.end()) {
            info.destroyedSpriteIndex = add(*remains, false, info.destroyedScaleCells, 0.0);
            const auto model = map.spriteModel(info.spriteSet);
            if (model && !model->debris.empty()) {
                sprites.get(info.destroyedSpriteIndex)->model = map.spriteModel(model->debris);
            }
        }
    }

    const auto body = isActor && !info.breakable() && !info.carrier ? map.spriteModel(instance.spriteSet) : nullptr;
    if (body && !body->debris.empty()) {
        info.shatters = true;
        info.destroyedSpriteIndex = add(*look, false, instance.scaleCells, 0.0);
        auto& pieces = *sprites.get(info.destroyedSpriteIndex);
        pieces.model = map.spriteModel(body->debris);
        pieces.setAnimation("death"); // For the renderer without models.
    }

    // Appending the effect sprites above may reallocate the collection.
    auto& sprite = *sprites.get(index);
    sprite.solidBody = info.blocksPlayer || isActor;
    sprite.stepsOver = !isActor && isAmmoPickup(info); // Full pockets must not turn it into a wall.
    if (isActor || (info.blocksPlayer && sprite.collisionRadius <= 0.0)) {
        sprite.collisionRadius = (std::max)(sprite.collisionRadius, sprite.scale * 0.28);
    }
    sprite.followsGround = isActor && !instance.passThroughWalls;

    if (!info.portal.empty()) {
        sprite.visible = false;
        sprite.growth = 0.0;
    }
    if (remembers(ledger.consumed, info.persistenceKey)) {
        sprite.visible = info.carrier;
        sprite.weaponTaken = info.carrier;
        info.consumed = true;
        if (auto* destroyed = sprites.get(info.destroyedSpriteIndex);
            destroyed && remembers(ledger.exploded, info.persistenceKey)) {
            destroyed->visible = true;
        }
    }

    if (isActor) {
        auto actor = makeActor(instance, sprite, index, info.persistenceKey);
        showInjury(actor, sprite);
        sprite.idleOffsetSeconds = static_cast<double>(index % 7) * 0.43;
        if (const auto state = ledger.actors.find(actor.persistenceKey); state != ledger.actors.end()) {
            applyActorState(actor, sprite, state->second);
        }
        if (info.shatters && actor.dead) {
            sprite.visible = false;
            leavePieces(sprite, *sprites.get(info.destroyedSpriteIndex));
        }
        actors.push_back(std::move(actor));
    }
    props.push_back(std::move(info));
    return index;
}

std::vector<std::pair<double, double>> Combat::actorPositions(const SpriteCollection& sprites) const
{
    std::vector<std::pair<double, double>> positions;
    positions.reserve(actors.size());
    for (const auto& actor : actors) {
        const auto* sprite = sprites.get(actor.spriteIndex);
        if (!actor.dead && sprite && sprite->visible) {
            positions.emplace_back(sprite->x, sprite->y);
        }
    }
    return positions;
}

void Combat::update(const ActorScene& scene, double deltaSeconds)
{
    if (actors.empty()) {
        return;
    }
    m_sounds.updateAudibility(scene, actors);
    m_portals.update(scene, *this, deltaSeconds);
    updateRangedAttacks(scene, deltaSeconds);
    m_actorSystem.update(scene.player, scene.sprites, scene.map, actors, deltaSeconds);
    m_sounds.updateWalk(scene, actors);
    m_sounds.updateVoices(scene, actors, deltaSeconds);
    updateMeleeAttacks(scene);
    syncActorStates(scene.sprites);
}

void Combat::advanceAnimations(SpriteCollection& sprites, double deltaSeconds)
{
    std::vector<std::size_t> actorSprites;
    actorSprites.reserve(actors.size());
    for (const auto& actor : actors) {
        actorSprites.push_back(actor.spriteIndex);
    }
    sprites.advanceAnimations(deltaSeconds, actorSprites);

    if (deltaSeconds <= 0.0) {
        return;
    }
    for (auto& info : props) {
        auto* destroyed = sprites.get(info.destroyedSpriteIndex);
        if (destroyed) {
            destroyed->modelTimeSeconds += deltaSeconds;
        }
        if (!info.explosionActive) {
            continue;
        }
        info.explosionElapsedSeconds += deltaSeconds;
        if (info.explosionElapsedSeconds < info.explosionDurationSeconds) {
            continue;
        }
        if (auto* explosion = sprites.get(info.explosionSpriteIndex)) {
            explosion->visible = false;
        }
        if (destroyed) {
            destroyed->visible = true;
        }
        info.explosionActive = false;
    }
}

void Combat::alertActors(const ActorScene& scene, const ViewWeapon& weapon)
{
    const auto cellSize = averageCellSize(scene.map);
    if (cellSize <= 0.0 || weapon.silent()) {
        return;
    }
    for (auto& actor : actors) {
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!actor.chasePlayer || !canBeHurt(actor) || !sprite || !sprite->visible) {
            continue;
        }
        const auto dx = sprite->x - scene.player.getX();
        const auto dy = sprite->y - scene.player.getY();
        const auto radius = noiseRadiusCells(weapon, actor);
        if (std::sqrt(dx * dx + dy * dy) / cellSize > radius) {
            continue;
        }
        if (actor.mind.enabled) {
            // Hearing a shot tells where it came from, not where the player goes next.
            if (std::sqrt(dx * dx + dy * dy) / cellSize > kNoiseTacticalRadiusCells) {
                continue;
            }
            const bool surprised = !actor.mind.engaged;
            actorTactics::alert(actor, { static_cast<double>(scene.player.getX()), static_cast<double>(scene.player.getY()) });
            if (surprised) {
                actor.mind.pauseSeconds = 0.2 + 0.08 * static_cast<double>(actor.spriteIndex % 6);
            }
        }
        actor.noiseAlertSecondsRemaining = (std::max)(actor.noiseAlertSecondsRemaining, kNoiseAlertSeconds);
        actor.noiseAlertRadiusCells =
            (std::max)(actor.noiseAlertRadiusCells, radius + actor.engagementHysteresisCells);
        actor.state = ActorState::Chasing;
    }
}

bool Combat::firePlayerWeapon(const ActorScene& scene, const ViewWeapon& weapon)
{
    if (weapon.damage() <= 0.0 || weapon.rangeCells() <= 0.0) {
        return false;
    }
    const auto range = weapon.rangeCells() * averageCellSize(scene.map);
    const auto aim = cameraRadians(scene.player);

    SpriteActor* bestActor = nullptr;
    RuntimeSpriteInfo* bestProp = nullptr;
    auto bestDistance = std::numeric_limits<double>::infinity();
    auto bestError = std::numeric_limits<double>::infinity();
    // Keeps the nearest target under the sights.
    const auto aimAt = [&](std::size_t spriteIndex, double minimumHalfAngle, double share) {
        const auto* sprite = scene.sprites.get(spriteIndex);
        if (!sprite || !sprite->visible) {
            return false;
        }
        const auto dx = sprite->x - scene.player.getX();
        const auto dy = sprite->y - scene.player.getY();
        const auto distance = std::sqrt(dx * dx + dy * dy);
        if (distance <= 1.0 || distance > range) {
            return false;
        }
        const auto error = std::abs(normalizeAngle(std::atan2(dy, dx) - aim));
        if (error > (std::max)(minimumHalfAngle, std::atan2(hitRadius(*sprite, share), distance))
            || scene.map.blocksAttack(scene.player.getPosition(), { sprite->x, sprite->y })) {
            return false;
        }
        if (distance < bestDistance || (std::abs(distance - bestDistance) < 1.0 && error < bestError)) {
            bestDistance = distance;
            bestError = error;
            return true;
        }
        return false;
    };

    for (auto& actor : actors) {
        if (canBeHurt(actor) && aimAt(actor.spriteIndex, kPi / 90.0, kActorHitShare)) {
            bestActor = &actor;
        }
    }
    for (auto& info : props) {
        if (canBeBroken(info) && aimAt(info.spriteIndex, kPi / 110.0, kPropHitShare)) {
            bestProp = &info;
        }
    }

    if (bestProp) {
        damageProp(scene, *bestProp, weapon.damage());
    }
    else if (bestActor) {
        damageActor(scene, *bestActor, *scene.sprites.get(bestActor->spriteIndex), weapon.damage(),
            scene.player.getPosition());
        if (!bestActor->dead) {
            actorTactics::alert(*bestActor, { static_cast<double>(scene.player.getX()), static_cast<double>(scene.player.getY()) });
            bestActor->mind.hurtSeconds = 2.0;
            bestActor->mind.decisionSeconds = 0.0;
        }
    }
    return bestProp || bestActor;
}

void Combat::damageProp(const ActorScene& scene, RuntimeSpriteInfo& info, double damage)
{
    if (!canBeBroken(info) || damage <= 0.0) {
        return;
    }
    info.explosiveHealth = (std::max)(0.0, info.explosiveHealth - damage);
    if (!info.persistenceKey.empty()) {
        ledger.propHealth[info.persistenceKey] = info.explosiveHealth;
    }
    if (info.explosiveHealth <= 0.0) {
        explode(scene, info);
    }
}

void Combat::applyActorState(SpriteActor& actor, Sprite& sprite, const RuntimeActorState& state) const
{
    sprite.x = state.x;
    sprite.y = state.y;
    sprite.facingRadians = state.facingRadians;
    sprite.modelFacingRadians.reset();
    sprite.visible = state.visible;
    sprite.growth = 1.0;
    actor.health = actor.maxHealth > 0.0 ? std::clamp(state.health, 0.0, actor.maxHealth) : state.health;
    showInjury(actor, sprite);
    actor.dead = state.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0);
    sprite.solidBody = !actor.dead;
    actor.deathAnimationStarted = state.deathAnimationStarted;
    actor.nextWalkSoundFrame = 0;
    actor.soundStop.request_stop();
    actor.shotStop.request_stop();
    if (!actor.dead) {
        actor.soundStop = {};
        return;
    }

    actor.health = 0.0;
    actor.state = ActorState::Idle;
    actor.collidesWithWorld = false;
    if (sprite.setAnimation("death")) {
        actor.deathAnimationStarted = true;
        sprite.advanceAnimation(999.0);
        sprite.visible = true;
    }
    else {
        sprite.visible = false;
    }
}

void Combat::storeActorState(const SpriteCollection& sprites, const SpriteActor& actor)
{
    const auto* sprite = sprites.get(actor.spriteIndex);
    if (actor.persistenceKey.empty() || !sprite) {
        return;
    }
    ledger.actors[actor.persistenceKey] = {
        sprite->x,
        sprite->y,
        sprite->facingRadians,
        actor.health,
        actor.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0),
        sprite->visible,
        actor.deathAnimationStarted
    };
}

void Combat::syncActorStates(const SpriteCollection& sprites)
{
    for (const auto& actor : actors) {
        storeActorState(sprites, actor);
    }
}

void Combat::markConsumed(const RuntimeSpriteInfo& info)
{
    if (!info.persistenceKey.empty()) {
        ledger.consumed[info.persistenceKey] = true;
    }
}

bool Combat::offersWeapon(const RuntimeSpriteInfo& info) const noexcept
{
    if (info.pickupWeapon.empty() || info.consumed) {
        return false;
    }
    return !info.carrier || std::any_of(actors.begin(), actors.end(),
        [&info](const SpriteActor& actor) { return actor.spriteIndex == info.spriteIndex && actor.dead; });
}

void Combat::syncPropStates()
{
    for (const auto& info : props) {
        if (info.persistenceKey.empty()) {
            continue;
        }
        if (info.breakable()) {
            ledger.propHealth[info.persistenceKey] =
                std::clamp(info.explosiveHealth, 0.0, (std::max)(1.0, info.explosiveHitPoints));
        }
        if (!info.consumed) {
            continue;
        }
        markConsumed(info);
        if (info.breakable() && (info.explosiveHealth <= 0.0 || info.explosionActive)) {
            ledger.exploded[info.persistenceKey] = true;
            ledger.propHealth[info.persistenceKey] = 0.0;
        }
    }
}

void Combat::damageActor(const ActorScene& scene, SpriteActor& actor, Sprite& sprite, double damage,
    std::pair<double, double> origin)
{
    actor.health = (std::max)(0.0, actor.health - damage);
    showInjury(actor, sprite);
    if (actor.maxHealth > 0.0) {
        sprite.flinch(sprite.x - origin.first, sprite.y - origin.second,
            std::clamp(damage / actor.maxHealth * 2.5, 0.15, 0.8));
    }
    if (actor.health <= 0.0) {
        killActor(scene, actor, sprite);
        return;
    }
    storeActorState(scene.sprites, actor);
    m_sounds.playHurt(scene, actor, sprite);
}

void Combat::killActor(const ActorScene& scene, SpriteActor& actor, Sprite& sprite)
{
    for (auto& info : props) {
        if (info.spriteIndex == actor.spriteIndex && info.explodes() && !info.consumed && !info.explosionActive) {
            explode(scene, info);
            return;
        }
    }

    actor.dead = true;
    sprite.solidBody = false;
    actor.state = ActorState::Idle;
    actor.collidesWithWorld = false;
    actor.health = 0.0;
    actor.soundStop.request_stop();
    actor.shotStop.request_stop();
    if (actor.deathAnimationStarted) {
        return;
    }
    if (shatter(scene, actor, sprite)) {
        actor.deathAnimationStarted = true;
    }
    else if (sprite.setAnimation("death")) {
        actor.deathAnimationStarted = true;
        actor.soundStop = {};
        m_sounds.playEvent(scene, sprite, "death", actor.soundStop.get_token());
    }
    else {
        sprite.visible = false;
    }
    storeActorState(scene.sprites, actor);
}

bool Combat::shatter(const ActorScene& scene, SpriteActor& actor, Sprite& sprite)
{
    const auto info = std::find_if(props.begin(), props.end(), [&actor](const RuntimeSpriteInfo& candidate) {
        return candidate.shatters && candidate.spriteIndex == actor.spriteIndex;
    });
    auto* pieces = info != props.end() ? scene.sprites.get(info->destroyedSpriteIndex) : nullptr;
    if (!pieces) {
        return false;
    }
    leavePieces(sprite, *pieces);
    pieces->modelTimeSeconds = 0.0;
    pieces->animationTimeSeconds = 0.0;
    pieces->animationFrameIndex = 0;
    sprite.visible = false;
    actor.soundStop = {};
    m_sounds.playEvent(scene, *pieces, "death", actor.soundStop.get_token());
    return true;
}

void Combat::explode(const ActorScene& scene, RuntimeSpriteInfo& info)
{
    auto* source = scene.sprites.get(info.spriteIndex);
    if (!canBeBroken(info) || !source || !source->visible) {
        return;
    }
    const auto x = source->x;
    const auto y = source->y;
    source->visible = false;
    info.consumed = true;
    info.explosiveHealth = 0.0;
    if (!info.persistenceKey.empty()) {
        ledger.consumed[info.persistenceKey] = true;
        ledger.exploded[info.persistenceKey] = true;
        ledger.propHealth[info.persistenceKey] = 0.0;
    }

    const auto actor = std::find_if(actors.begin(), actors.end(),
        [&info](const SpriteActor& candidate) { return candidate.spriteIndex == info.spriteIndex; });
    if (actor != actors.end()) {
        actor->dead = true;
        actor->state = ActorState::Idle;
        actor->collidesWithWorld = false;
        actor->health = 0.0;
        actor->soundStop.request_stop();
        actor->shotStop.request_stop();
        actor->deathAnimationStarted = true;
        storeActorState(scene.sprites, *actor);
    }

    auto* destroyed = scene.sprites.get(info.destroyedSpriteIndex);
    bool effectReplaced = false;
    if (destroyed) {
        destroyed->x = x;
        destroyed->y = y;
        // Three-dimensional debris starts flying with the effect instead of appearing after it.
        destroyed->visible = destroyed->model != nullptr;
        destroyed->modelTimeSeconds = 0.0;
        effectReplaced = destroyed->model && destroyed->model->replacesEffect;
    }

    if (auto* explosion = scene.sprites.get(info.explosionSpriteIndex)) {
        const std::string animation = !info.damageEffectAnimation.empty() ? info.damageEffectAnimation
            : equalsIgnoreCase(info.damageResponseType, "break") ? "break" : "explode";
        explosion->x = x;
        explosion->y = y;
        explosion->verticalOffset = source->verticalOffset;
        explosion->visible = !effectReplaced;
        explosion->setAnimationOrFallback(animation, "idle");
        explosion->animationTimeSeconds = 0.0;
        explosion->animationFrameIndex = 0;
        info.explosionActive = true;
        info.explosionElapsedSeconds = 0.0;
        info.explosionDurationSeconds = animationSeconds(*explosion, animation, 0.65);
    }
    else if (destroyed) {
        destroyed->visible = true;
    }

    m_sounds.play(!info.damageEffectSound.empty() ? info.damageEffectSound
        : info.explodes() ? std::string(kExplosionSound) : std::string());
    if (info.explodes()) {
        damageAround(scene, info, x, y);
    }
}

void Combat::damageAround(const ActorScene& scene, const RuntimeSpriteInfo& source, double x, double y)
{
    const auto cellSize = averageCellSize(scene.map);
    if (cellSize <= 0.0 || source.explosionDamage <= 0.0) {
        return;
    }
    const auto radiusCells = (std::max)(0.1, source.explosionRadiusCells);
    const auto damageAt = [&](double targetX, double targetY) {
        const auto dx = targetX - x;
        const auto dy = targetY - y;
        const auto distance = std::sqrt(dx * dx + dy * dy);
        return distance > radiusCells * cellSize
            ? 0.0
            : source.explosionDamage * std::clamp(1.0 - distance / cellSize / radiusCells, 0.0, 1.0);
    };

    for (auto& actor : actors) {
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!canBeHurt(actor) || !sprite || !sprite->visible) {
            continue;
        }
        if (const auto damage = damageAt(sprite->x, sprite->y); damage > 0.0) {
            damageActor(scene, actor, *sprite, damage, { x, y });
        }
    }

    m_player.takeDamage(damageAt(scene.player.getX(), scene.player.getY()));

    std::vector<std::pair<std::size_t, double>> damagedProps;
    for (std::size_t index = 0; index < props.size(); ++index) {
        const auto* sprite = scene.sprites.get(props[index].spriteIndex);
        if (&props[index] == &source || !canBeBroken(props[index]) || !sprite || !sprite->visible) {
            continue;
        }
        if (const auto damage = damageAt(sprite->x, sprite->y); damage > 0.0) {
            damagedProps.emplace_back(index, damage);
        }
    }
    for (const auto& [index, damage] : damagedProps) {
        damageProp(scene, props[index], damage);
    }
}

void Combat::shootAtPlayer(const ActorScene& scene, SpriteActor& shooter, const Sprite& shooterSprite)
{
    const double playerX = scene.player.getX();
    const double playerY = scene.player.getY();
    const auto dx = playerX - shooterSprite.x;
    const auto dy = playerY - shooterSprite.y;
    auto hitDistance = std::sqrt(dx * dx + dy * dy);
    SpriteActor* hitActor = nullptr;
    RuntimeSpriteInfo* hitProp = nullptr;
    // The first body on the line of fire takes the shot.
    const auto intercepts = [&](std::size_t spriteIndex, double share) {
        const auto* sprite = scene.sprites.get(spriteIndex);
        if (!sprite || !sprite->visible) {
            return false;
        }
        const auto distance = distanceAlongSegment(shooterSprite.x, shooterSprite.y,
            sprite->x, sprite->y, playerX, playerY, hitRadius(*sprite, share));
        if (distance >= hitDistance) {
            return false;
        }
        hitDistance = distance;
        return true;
    };

    for (auto& actor : actors) {
        if (&actor != &shooter && canBeHurt(actor) && intercepts(actor.spriteIndex, kActorHitShare)) {
            hitActor = &actor;
        }
    }
    for (auto& info : props) {
        if (info.spriteIndex != shooter.spriteIndex && canBeBroken(info)
            && intercepts(info.spriteIndex, kPropHitShare)) {
            hitProp = &info;
        }
    }

    const auto cellSize = averageCellSize(scene.map);
    const auto distanceCells = cellSize > 0.0 ? (std::max)(1.0, hitDistance / cellSize) : 1.0;
    const auto damage = shooter.attackDamage / (distanceCells * distanceCells);
    if (hitProp) {
        damageProp(scene, *hitProp, damage);
    }
    else if (hitActor) {
        damageActor(scene, *hitActor, *scene.sprites.get(hitActor->spriteIndex), damage,
            { shooterSprite.x, shooterSprite.y });
    }
    else {
        m_player.takeDamage(damage);
    }
}

void Combat::updateMeleeAttacks(const ActorScene& scene)
{
    const auto cellSize = averageCellSize(scene.map);
    for (auto& actor : actors) {
        if (actor.rangedAttack || actor.attackDamage <= 0.0 || actor.attackCooldownRemaining > 0.0
            || actor.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0)
            || (actor.mind.enabled && (!actor.mind.engaged || actor.mind.pauseSeconds > 0.0))) {
            continue;
        }
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        const auto range = (std::max)(0.35, actor.stoppingDistanceCells + 0.1) * cellSize;
        if (!sprite || !sprite->visible || !seesPlayer(scene, actor, *sprite, range)) {
            continue;
        }

        sprite->setAnimationOrFallback("attack", "idle");
        sprite->restartModelAttack();
        m_sounds.playEffect(scene, actor, *sprite, kMeleeAttackSound, 75, ActorSounds::Kind::Local);
        m_sounds.playEvent(scene, *sprite, "attack", actor.soundStop.get_token());
        m_player.takeDamage(actor.attackDamage);
        actor.attackCooldownRemaining = (std::max)(0.1, actor.attackCooldownSeconds);
    }
}

void Combat::updateRangedAttacks(const ActorScene& scene, double deltaSeconds)
{
    if (deltaSeconds <= 0.0) {
        return;
    }
    const auto cellSize = averageCellSize(scene.map);
    for (auto& actor : actors) {
        if (!actor.rangedAttack || actor.attackDamage <= 0.0
            || actor.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0)) {
            continue;
        }
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || !sprite->visible) {
            continue;
        }
        const auto range = cellSize
            * (actor.attackRangeCells > 0.0 ? actor.attackRangeCells : actor.detectionRadiusCells);
        if (!seesPlayer(scene, actor, *sprite, range)) {
            actor.attackBurstShotsRemaining = 0;
            actor.attackHoldSecondsRemaining = 0.0;
            continue;
        }
        if (actor.attackCooldownRemaining > 0.0 || !actorTactics::mayShoot(actors, actor)) {
            continue;
        }
        if (actor.attackBurstShotsRemaining <= 0) {
            actor.attackBurstShotsRemaining = (std::max)(1, actor.attackBurstShots);
        }

        sprite->facingRadians = std::atan2(scene.player.getY() - sprite->y, scene.player.getX() - sprite->x);
        if (sprite->facingRadians < 0.0) {
            sprite->facingRadians += kPi * 2.0;
        }
        sprite->setAnimationOrFallback("attack", "idle");
        sprite->restartModelAttack();
        if (!m_sounds.playEvent(scene, *sprite, "attack", actor.shotStop.get_token(), ActorSounds::Kind::Shot)) {
            m_sounds.playEffect(scene, actor, *sprite, rangedAttackSound, 70, ActorSounds::Kind::Shot);
        }
        shootAtPlayer(scene, actor, *sprite);

        --actor.attackBurstShotsRemaining;
        actor.attackHoldSecondsRemaining = std::clamp(actor.attackCooldownSeconds * 0.45, 0.12, 0.35);
        actor.attackCooldownRemaining = (std::max)(0.1,
            actor.attackBurstShotsRemaining > 0 ? actor.attackCooldownSeconds : actor.attackBurstPauseSeconds);
    }
}
