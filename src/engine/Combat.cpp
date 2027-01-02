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
constexpr double kMissileTurnPerSecond = 0.55; // Radians.
constexpr double kLauncherAside = 0.17; // Shares of the height of the shooter.
constexpr double kLauncherHeight = 0.86;
constexpr double kVolleyGapSeconds = 0.28;
constexpr const char* kMeleeAttackSound = "effects/enemies/punch1.ogg";
constexpr double kBeamCells = 8.0;
constexpr double kBeamCosine = 0.94; // Of half the angle of the bright part.
constexpr double kDazzledSeconds = 0.5; // In the beam, before an enemy comes.
constexpr double kNoiseAlertSeconds = 6.0;
constexpr double kNoiseRadiusMultiplier = 2.75;
constexpr double kNoiseExtraRadiusCells = 6.0;
constexpr double kNoiseMinimumRadiusCells = 8.0;
constexpr double kNoiseMaximumRadiusCells = 24.0;
constexpr double kNoiseTacticalRadiusCells = 9.0; // Beyond it a shot does not draw an enemy that plans its way.
// Share of a sprite's size that shots can hit when its collision radius is smaller.
constexpr double kActorHitShare = 0.22;
constexpr double kPropHitShare = 0.28;
constexpr double kPlasmaRangeCells = 24.0; // Enough to cross any level.
constexpr double kBulletRangeCells = 45.0; // How far a bullet still leaves a hole.
constexpr double kPlasmaBodyCells = 0.18; // How near a shot must pass to burn the player.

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
    info.recording = instance.recording;
    info.fixed = instance.fixed;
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
    std::size_t spriteIndex, const std::string& persistenceKey, const DifficultyRules& rules)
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
    if (instance.area) {
        const auto width = sprite.x / (std::max)(0.001, instance.xCell);
        const auto depth = sprite.y / (std::max)(0.001, instance.yCell);
        const auto& cells = *instance.area;
        actor.area = { cells[0] * width, cells[1] * depth, cells[2] * width, cells[3] * depth };
    }
    actor.engagementHysteresisCells = instance.engagementHysteresisCells;
    actor.patrolCircuit = instance.patrolCircuit;
    actor.stoppingDistanceCells = instance.stoppingDistanceCells;
    actor.collidesWithWorld = !instance.passThroughWalls;
    // A stronger player is the same as weaker enemies.
    const auto health = actor.chasePlayer ? 1.0 / rules.playerDamage : 1.0;
    actor.maxHealth = (std::max)(0.0, instance.maxHealth * health);
    actor.health = std::clamp(instance.health * health, 0.0, actor.maxHealth);
    actor.attackDamage = (std::max)(0.0, instance.attackDamage * rules.enemyDamage);
    actor.rangedAttack = instance.rangedAttack;
    actor.projectileSpeedCells = (std::max)(0.0, instance.projectileSpeedCells);
    actor.attackRangeCells = (std::max)(0.0, instance.attackRangeCells);
    actor.attackCooldownSeconds = (std::max)(0.1, instance.attackCooldownSeconds);
    actor.attackFovDegrees = (std::max)(1.0, instance.attackFovDegrees);
    actor.attackBurstShots = (std::max)(1, instance.attackBurstShots);
    actor.attackBurstPauseSeconds = (std::max)(0.1, instance.attackBurstPauseSeconds);
    actor.missileDamage = (std::max)(0.0, instance.missileDamage * rules.enemyDamage);
    actor.missileSpeedCells = (std::max)(1.0, instance.missileSpeedCells);
    actor.missileBlastCells = (std::max)(0.3, instance.missileBlastCells);
    actor.missileIntervalSeconds = (std::max)(1.0, instance.missileIntervalSeconds);
    // The first plasma comes first, and two of them never launch together.
    actor.missileSecondsRemaining = 1.5 + static_cast<double>(spriteIndex % 4) * 0.7;
    actor.launcher = instance.launcher;
    actor.launcher.damage = (std::max)(0.0, actor.launcher.damage * rules.enemyDamage);
    actor.launcherSecondsRemaining = 0.6 + static_cast<double>(spriteIndex % 4) * 0.4;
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
    m_purge.reset();
    m_truceSeconds = 0.0;
    for (auto& actor : actors) {
        actor.soundStop.request_stop();
        actor.shotStop.request_stop();
    }
    actors.clear();
    props.clear();
    m_portals.clear();
    plasma.clear();
    m_map = nullptr;
    m_sounds.reset();
}

void Combat::enterLevel(WorldMap& map, const std::string& layer)
{
    m_map = &map;
    m_layer = layer;
    ledger.visitedLayers.insert(layer);
    for (const auto& key : ledger.brokenGlass) {
        if (key.starts_with(layer + ":")) {
            char* end = nullptr;
            const auto row = std::strtol(key.c_str() + layer.size() + 1, &end, 10);
            const auto column = *end == ':' ? std::strtol(end + 1, nullptr, 10) : -1;
            map.breakGlass(static_cast<int>(row), static_cast<int>(column));
        }
    }
    for (std::size_t index = 0; index < map.crushables().size(); ++index) {
        if (ledger.crushed.contains(layer + ":" + std::to_string(index))) {
            map.crush(index, WorldMap::Crushable::kFoldSeconds + WorldMap::Crushable::kSettleSeconds);
        }
    }
}

void Combat::crushUnderfoot(const ActorScene& scene, double deltaSeconds)
{
    if (m_map != &scene.map || m_map->crushables().empty()) {
        return;
    }
    m_map->advanceCrushed(deltaSeconds);
    const auto cell = averageCellSize(scene.map);
    for (std::size_t index = 0; index < m_map->crushables().size(); ++index) {
        const auto& object = m_map->crushables()[index];
        if (object.seconds) {
            continue;
        }
        const auto& model = m_map->getModels()[object.model];
        const auto treads = [&](const SpriteActor& actor) {
            const auto* sprite = scene.sprites.get(actor.spriteIndex);
            return sprite && sprite->visible && std::abs(sprite->verticalOffset) < cell * 0.05
                && m_map->standsOn(object, { sprite->x, sprite->y }, sprite->collisionRadius * 0.6);
        };
        if (!m_map->standsOn(object, scene.player.getPosition(), cell * 0.1)
            && std::none_of(actors.begin(), actors.end(), treads)) {
            continue;
        }
        m_map->crush(index);
        ledger.crushed.insert(m_layer + ":" + std::to_string(index));
        Sprite place;
        place.x = model.x;
        place.y = model.y;
        if (const auto volume = static_cast<int>(std::lround(90.0 * m_sounds.gain(scene, place)));
            volume > 0 && !model.crushSound.empty()) {
            m_sounds.play(model.crushSound, volume);
        }
    }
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
    if (!instance.visible || look == looks.end() || difficulty < instance.fromDifficulty) {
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
    // What waits under the floor for its scene is in nobody's way.
    sprite.solidBody = (info.blocksPlayer || isActor) && sprite.verticalOffset + sprite.scale > 0.0;
    sprite.stepsOver = !isActor && isAmmoPickup(info); // Full pockets must not turn it into a wall.
    if (isActor || (info.blocksPlayer && sprite.collisionRadius <= 0.0)) {
        sprite.collisionRadius = (std::max)(sprite.collisionRadius, sprite.scale * 0.28);
    }
    // Things lie on the floor of a ditch or of a rampart. Their offset counts from there.
    sprite.followsGround = isActor ? !instance.passThroughWalls : map.floorHeightAt(sprite.x, sprite.y) != 0.0;

    if (!info.portal.empty()) {
        sprite.visible = false;
        sprite.growth = 0.0;
    }
    if (remembers(ledger.consumed, info.persistenceKey)) {
        sprite.visible = info.carrier || info.fixed;
        sprite.weaponTaken = info.carrier;
        info.consumed = true;
        if (auto* destroyed = sprites.get(info.destroyedSpriteIndex);
            destroyed && remembers(ledger.exploded, info.persistenceKey)) {
            destroyed->visible = true;
        }
    }

    if (isActor) {
        auto actor = makeActor(instance, sprite, index, info.persistenceKey, rulesOf(difficulty));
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

void Combat::update(const ActorScene& scene, double deltaSeconds, bool flashlight)
{
    updateWading(scene, deltaSeconds);
    updatePlasma(scene, deltaSeconds);
    for (auto& actor : actors) {
        auto* body = actor.fall ? scene.sprites.get(actor.spriteIndex) : nullptr;
        if (body && !actor.fall->advance(scene.map, *body, deltaSeconds)) {
            actor.fall.reset();
        }
    }
    if (m_purge) {
        updatePurge(scene, deltaSeconds);
        return;
    }
    if (truce()) {
        m_truceSeconds -= deltaSeconds;
        plasma.bolts.clear();
        return;
    }
    if (actors.empty()) {
        return;
    }
    if (flashlight) {
        lureActors(scene, deltaSeconds);
    }
    m_sounds.updateAudibility(scene, actors);
    m_portals.update(scene, *this, deltaSeconds);
    updateRangedAttacks(scene, deltaSeconds);
    updateLaunchers(scene, deltaSeconds);
    m_actorSystem.update(scene.player, scene.sprites, scene.map, actors, deltaSeconds);
    m_sounds.updateWalk(scene, actors);
    m_sounds.updateVoices(scene, actors, deltaSeconds);
    updateMeleeAttacks(scene);
    syncActorStates(scene.sprites);
}

void Combat::startPurge(const ActorScene& scene)
{
    if (!m_purge) {
        m_purge = Purge{ scene.player.getPosition() };
    }
}

void Combat::updatePurge(const ActorScene& scene, double deltaSeconds)
{
    constexpr Plasma::Point light{ 0.35, 0.85, 1.0 };
    auto& purge = *m_purge;
    purge.seconds += deltaSeconds;
    const auto cell = averageCellSize(scene.map);
    const auto radius = purge.seconds * kPurgeCellsPerSecond * cell;
    const auto [x, y] = purge.center;
    std::erase_if(plasma.bolts, [&](const auto& bolt) { return std::hypot(bolt.at[0] - x, bolt.at[2] - y) < radius; });
    for (auto& actor : actors) {
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || actor.dead || actor.maxHealth <= 0.0 || std::hypot(sprite->x - x, sprite->y - y) > radius) {
            continue;
        }
        const auto ground = scene.map.groundHeightAt(sprite->x, sprite->y);
        plasma.burst({ sprite->x, ground + sprite->verticalOffset + sprite->scale * 0.5, sprite->y }, 0.0, light);
        damageActor(scene, actor, *sprite, actor.maxHealth * 100.0, purge.center);
    }
    // The front of the wave.
    if (purge.seconds >= purge.nextSparks) {
        purge.nextSparks = purge.seconds + 0.12;
        constexpr int count = 7;
        for (int i = 0; i < count; ++i) {
            const auto angle = 2.0 * kPi * (i + random(0.0, 1.0)) / count;
            const auto px = x + radius * std::cos(angle), py = y + radius * std::sin(angle);
            if (px > 0.0 && py > 0.0 && px < scene.map.getColCount() * cell && py < scene.map.getRowCount() * cell) {
                plasma.burst({ px, scene.map.groundHeightAt(px, py) + 0.25 * cell, py }, 0.0, light);
            }
        }
    }
    syncActorStates(scene.sprites);
    const auto across = std::hypot(double(scene.map.getColCount()), double(scene.map.getRowCount()));
    if (purge.seconds > across / kPurgeCellsPerSecond * 0.75 + kPurgeRestSeconds) {
        // Whoever stood too far away does not get up again.
        for (auto& actor : actors) {
            if (auto* sprite = scene.sprites.get(actor.spriteIndex); sprite && !actor.dead && actor.maxHealth > 0.0) {
                damageActor(scene, actor, *sprite, actor.maxHealth * 100.0, purge.center);
            }
        }
        m_purge.reset();
    }
}

// Foul water wears the player down a point at a time.
void Combat::updateWading(const ActorScene& scene, double deltaSeconds)
{
    const auto [x, y] = scene.player.getPosition();
    const auto* water = deltaSeconds > 0.0 ? scene.map.liquidAt(x, y) : nullptr;
    if (!water || water->damagePerSecond <= 0.0) {
        m_wadingDamage = (std::min)(m_wadingDamage, 0.5); // Crossing it again and again is not free.
        return;
    }
    m_wadingDamage += water->damagePerSecond * deltaSeconds;
    if (m_wadingDamage >= 1.0) {
        m_wadingDamage -= 1.0;
        m_player.takeDamage(1.0);
        m_sounds.play(wadingSound, 60);
    }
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
    if (weapon.projectileSpeedCells() > 0.0) {
        launchPlayerPlasma(scene, weapon);
        return false;
    }
    const auto cell = averageCellSize(scene.map);
    const auto [actor, prop] = aimedTarget(scene, weapon.rangeCells() * cell, weapon.aiming());
    if (prop) {
        damageProp(scene, *prop, weapon.damage());
    }
    else if (actor) {
        hitActor(scene, *actor, weapon.damage());
    }
    else {
        const double x = scene.player.getX(), y = scene.player.getY();
        const Plasma::Point eye{ x, scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj(), y };
        const bool blade = weapon.rangeCells() < 2.0;
        const auto spread = weapon.pellets() > 1 ? 0.045 : weapon.aiming() ? 0.0 : 0.016;
        for (int i = 0; i < weapon.pellets(); ++i) {
            const auto heading = cameraRadians(scene.player) + random(-spread, spread);
            markShot(scene, eye, { std::cos(heading), viewClimb(scene.player, scene.map) + random(-spread, spread), std::sin(heading) },
                blade ? weapon.rangeCells() * cell : kBulletRangeCells * cell, !blade);
        }
    }
    return prop || actor;
}

double Combat::random(double low, double high)
{
    return std::uniform_real_distribution<double>(low, high)(m_random);
}

void Combat::markShot(const ActorScene& scene, Plasma::Point from, Plasma::Point direction, double range, bool bullet)
{
    const auto cell = averageCellSize(scene.map);
    const auto length = std::hypot(direction[0], direction[1], direction[2]);
    const auto stride = (std::min)(range, cell * 0.5);
    if (length <= 0.0 || stride <= 0.0) {
        return;
    }
    for (auto& axis : direction) {
        axis /= length;
    }
    const auto ahead = [&](double distance) {
        return Plasma::Point{ from[0] + direction[0] * distance, from[1] + direction[1] * distance, from[2] + direction[2] * distance };
    };
    for (double travelled = 0.0; travelled < range; travelled += stride) {
        auto impact = plasma.trace(scene.map, from, ahead(stride), Plasma::kBulletRadiusCells);
        if (!impact) {
            from = ahead(stride);
            continue;
        }
        const auto at = ahead(stride * impact->share);
        if (impact->glass && hitGlass(scene, *impact, at, direction)) {
            continue; // On through the opening.
        }
        if (bullet && impact->mark && !impact->glass) {
            impact->mark->stain = Plasma::Stain::Bullet;
            const auto& normal = impact->mark->normal;
            plasma.smoke.push_back({ { at[0] + normal[0] * cell * 0.03, at[1] + normal[1] * cell * 0.03, at[2] + normal[2] * cell * 0.03 }, 0.0, 0.4 });
            plasma.burn(std::move(*impact->mark));
        }
        return;
    }
}

bool Combat::hitGlass(const ActorScene& scene, const Plasma::Impact& impact, const Plasma::Point& at, const Plasma::Point& direction)
{
    const auto [row, column] = *impact.glass;
    const auto pane = scene.map.glassAt({ impact.mark->at[0], impact.mark->at[2] }, impact.mark->at[1]);
    const bool shatters = pane && m_map == &scene.map && m_map->breakGlass(row, column);
    // From in front of the wall, which is thicker than the glass and would silence it.
    Sprite place;
    place.x = at[0] + impact.mark->normal[0] * averageCellSize(scene.map) * 0.2;
    place.y = at[2] + impact.mark->normal[2] * averageCellSize(scene.map) * 0.2;
    if (const auto volume = static_cast<int>(std::lround(90.0 * m_sounds.gain(scene, place, ActorSounds::Kind::Shot))); volume > 0) {
        m_sounds.play(shatters ? glassBreakSound : glassCrackSound, volume);
    }
    if (!shatters) {
        const auto near = std::any_of(plasma.marks.begin(), plasma.marks.end(), [&](const Plasma::Mark& mark) {
            return mark.stain == Plasma::Stain::Crack
                && std::hypot(mark.at[0] - at[0], mark.at[1] - at[1], mark.at[2] - at[2]) < mark.radius * 0.25;
        });
        if (auto crack = plasma.trace(scene.map, { at[0] - direction[0] * 8.0, at[1] - direction[1] * 8.0, at[2] - direction[2] * 8.0 },
                { at[0] + direction[0] * 8.0, at[1] + direction[1] * 8.0, at[2] + direction[2] * 8.0 }, Plasma::kCrackRadiusCells);
            crack && crack->glass && !near) {
            crack->mark->stain = Plasma::Stain::Crack;
            plasma.burn(std::move(*crack->mark));
        }
        return false;
    }
    ledger.brokenGlass.insert(m_layer + ":" + std::to_string(row) + ":" + std::to_string(column));
    const auto cell = averageCellSize(scene.map);
    constexpr int pieces = 34;
    for (int i = 0; i < pieces; ++i) {
        // Most of them follow the shot. The rest drop on this side.
        const auto push = cell * (i % 4 ? random(0.2, 1.3) : random(-0.7, -0.1));
        plasma.shards.push_back({ { random(pane->west, pane->east), random(pane->bottom, pane->top), random(pane->north, pane->south) },
            { direction[0] * push + cell * random(-0.25, 0.25), cell * random(-0.3, 0.7), direction[2] * push + cell * random(-0.25, 0.25) },
            cell * random(0.02, 0.07), random(0.0, 2.0 * kPi), random(-9.0, 9.0), random(0.0, 2.0) });
    }
    if (plasma.shards.size() > Plasma::kMaxShards) {
        plasma.shards.erase(plasma.shards.begin(), plasma.shards.end() - Plasma::kMaxShards);
    }
    return true;
}

void Combat::blacken(const ActorScene& scene, const Plasma::Point& at, double radiusCells)
{
    const auto cell = averageCellSize(scene.map);
    const auto size = std::clamp(radiusCells * 0.3, 0.22, 0.6);
    const auto look = [&](const Plasma::Point& direction, double cells) {
        const Plasma::Point to{ at[0] + direction[0] * cells * cell, at[1] + direction[1] * cells * cell, at[2] + direction[2] * cells * cell };
        auto impact = plasma.trace(scene.map, at, to, size);
        if (!impact || !impact->mark) {
            return;
        }
        if (impact->glass) {
            hitGlass(scene, *impact, impact->mark->at, direction);
            return;
        }
        auto& mark = *impact->mark;
        const bool covered = std::any_of(plasma.marks.begin(), plasma.marks.end(), [&](const Plasma::Mark& other) {
            return other.stain == Plasma::Stain::Soot
                && std::hypot(other.at[0] - mark.at[0], other.at[1] - mark.at[1], other.at[2] - mark.at[2]) < cell * size * 0.8;
        });
        if (!covered) {
            mark.stain = Plasma::Stain::Soot;
            plasma.burn(std::move(mark));
        }
    };
    look({ 0.0, -1.0, 0.0 }, 0.8);
    look({ 0.0, 1.0, 0.0 }, 0.8);
    constexpr int directions = 12;
    for (int i = 0; i < directions; ++i) {
        const auto angle = 2.0 * kPi * i / directions;
        look({ std::cos(angle), 0.0, std::sin(angle) }, (std::max)(0.7, radiusCells * 0.6));
    }
}

void Combat::hitActor(const ActorScene& scene, SpriteActor& actor, double damage)
{
    damageActor(scene, actor, *scene.sprites.get(actor.spriteIndex), damage, scene.player.getPosition());
    if (!actor.dead) {
        actorTactics::alert(actor, { static_cast<double>(scene.player.getX()), static_cast<double>(scene.player.getY()) });
        actor.mind.hurtSeconds = 2.0;
        actor.mind.decisionSeconds = 0.0;
    }
}

void Combat::lureActors(const ActorScene& scene, double deltaSeconds)
{
    const auto cell = averageCellSize(scene.map);
    const auto aim = cameraRadians(scene.player);
    const auto climb = viewClimb(scene.player, scene.map);
    const auto [x, y] = scene.player.getPosition();
    const auto eye = scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj();
    const ActorMind::Point source{ static_cast<double>(x), static_cast<double>(y) };
    for (auto& actor : actors) {
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        // One that has come as far as it may goes home before it follows the light again.
        if (!actor.chasePlayer || !canBeHurt(actor) || !sprite || !sprite->visible
            || (actor.mind.returning && actor.patrolRadiusCells > 0.0)) {
            continue;
        }
        const auto dx = sprite->x - x, dy = sprite->y - y;
        const auto away = std::hypot(dx, dy);
        if (away <= 0.0 || away > kBeamCells * cell) {
            continue;
        }
        // The part of the body that is nearest to the middle of the beam.
        const auto feet = scene.map.groundHeightAt(sprite->x, sprite->y) + sprite->verticalOffset;
        const auto rise = std::clamp(eye + climb * away, feet, feet + sprite->scale) - eye;
        const auto aligned = (dx * std::cos(aim) + dy * std::sin(aim) + rise * climb)
            / (std::hypot(away, rise) * std::hypot(1.0, climb));
        if (aligned < kBeamCosine || scene.map.blocksAttack(source, { sprite->x, sprite->y })) {
            continue;
        }
        if (!actor.mind.enabled) {
            actor.noiseAlertSecondsRemaining = (std::max)(actor.noiseAlertSecondsRemaining, 1.0);
            actor.noiseAlertRadiusCells = (std::max)(actor.noiseAlertRadiusCells, kBeamCells);
            continue;
        }
        actor.mind.lastSeen = source;
        actor.mind.awareness += deltaSeconds / kDazzledSeconds;
        if (actor.mind.engaged || actor.mind.awareness >= 1.0) {
            actorTactics::alert(actor, source);
        }
    }
}

Combat::Target Combat::aimedTarget(const ActorScene& scene, double range, bool precise)
{
    const auto aim = cameraRadians(scene.player);
    const auto [playerX, playerY] = scene.player.getPosition();
    const auto eye = scene.map.groundHeightAt(playerX, playerY) + scene.map.getCellDy() * scene.player.getCenterProj();
    const auto climb = viewClimb(scene.player, scene.map);
    Target best;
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
        if (precise) {
            // Through a telescopic sight the shot goes where the cross is, not somewhere near it.
            minimumHalfAngle = kPi / 720.0;
            const auto height = eye + climb * distance;
            const auto feet = scene.map.groundHeightAt(sprite->x, sprite->y) + sprite->verticalOffset;
            const auto slack = sprite->scale * 0.06;
            if (height < feet - slack || height > feet + sprite->scale + slack) {
                return false;
            }
        }
        const auto error = std::abs(normalizeAngle(std::atan2(dy, dx) - aim));
        if (error > (std::max)(minimumHalfAngle, std::atan2(hitRadius(*sprite, share), distance))) {
            return false;
        }
        // What the telescope shows above a low wall or beside a tree can be hit there.
        const auto blocked = precise
            ? !plasma.clearView(scene.map, { playerX, eye, playerY },
                { playerX + std::cos(aim) * distance, eye + climb * distance, playerY + std::sin(aim) * distance })
            : scene.map.blocksAttack(scene.player.getPosition(), { sprite->x, sprite->y });
        if (blocked) {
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
            best.actor = &actor;
        }
    }
    for (auto& info : props) {
        if (canBeBroken(info) && aimAt(info.spriteIndex, kPi / 110.0, kPropHitShare)) {
            best = { nullptr, &info };
        }
    }
    return best;
}

void Combat::launchPlayerPlasma(const ActorScene& scene, const ViewWeapon& weapon)
{
    const auto cell = averageCellSize(scene.map);
    const double x = scene.player.getX();
    const double y = scene.player.getY();
    const auto heading = cameraRadians(scene.player);
    const auto dx = std::cos(heading);
    const auto dy = std::sin(heading);
    const auto eye = scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj();

    // The barrel is a little ahead of the eyes, below them and to the right.
    Plasma::Point from{ x + dx * 0.25 * cell - dy * 0.05 * cell, eye - 0.1 * cell, y + dy * 0.25 * cell + dx * 0.05 * cell };
    if (scene.map.blocksAttack({ x, y }, { from[0], from[2] })) {
        from = { x, eye - 0.05 * cell, y };
    }
    // It meets the middle of the picture where the target is.
    const auto range = weapon.rangeCells() * cell;
    const auto [actor, prop] = aimedTarget(scene, range);
    auto distance = (std::min)(range, 6.0 * cell);
    auto height = eye + distance * viewClimb(scene.player, scene.map);
    if (const auto* target = actor || prop ? scene.sprites.get(actor ? actor->spriteIndex : prop->spriteIndex) : nullptr) {
        distance = std::hypot(target->x - x, target->y - y);
        height = scene.map.groundHeightAt(target->x, target->y) + target->verticalOffset + target->scale * 0.45;
    }
    distance = (std::max)(distance, 0.5 * cell);
    const Plasma::Point toward{ x + dx * distance - from[0], height - from[1], y + dy * distance - from[2] };
    const auto speed = weapon.projectileSpeedCells() * cell / std::hypot(toward[0], toward[1], toward[2]);
    plasma.bolts.push_back({ from, { toward[0] * speed, toward[1] * speed, toward[2] * speed },
        weapon.damage(), range, {} });
}

void Combat::launchEnemyPlasma(const ActorScene& scene, const SpriteActor& shooter, const Sprite& sprite)
{
    const auto cell = averageCellSize(scene.map);
    const double x = scene.player.getX();
    const double y = scene.player.getY();
    const auto dx = std::cos(sprite.facingRadians);
    const auto dy = std::sin(sprite.facingRadians);
    Plasma::Point from{ sprite.x + (dx * 0.4 - dy * 0.24) * sprite.scale,
        scene.map.groundHeightAt(sprite.x, sprite.y) + sprite.verticalOffset + sprite.scale * 0.32,
        sprite.y + (dy * 0.4 + dx * 0.24) * sprite.scale };
    if (scene.map.blocksAttack({ sprite.x, sprite.y }, { from[0], from[2] })) {
        from[0] = sprite.x;
        from[2] = sprite.y;
    }
    // Whoever keeps moving can dodge it.
    const Plasma::Point toward{ x - from[0],
        scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj() * 0.85 - from[1], y - from[2] };
    const auto speed = shooter.projectileSpeedCells * cell / (std::max)(1.0, std::hypot(toward[0], toward[1], toward[2]));
    plasma.bolts.push_back({ from, { toward[0] * speed, toward[1] * speed, toward[2] * speed },
        shooter.attackDamage, kPlasmaRangeCells * cell, shooter.spriteIndex });
}

void Combat::launchMissile(const ActorScene& scene, const SpriteActor& shooter, const Sprite& sprite)
{
    const auto cell = averageCellSize(scene.map);
    const double x = scene.player.getX();
    const double y = scene.player.getY();
    const auto dx = std::cos(sprite.facingRadians);
    const auto dy = std::sin(sprite.facingRadians);
    // From the launcher on the right shoulder.
    Plasma::Point from{ sprite.x + (dx * 0.18 - dy * kLauncherAside) * sprite.scale,
        scene.map.groundHeightAt(sprite.x, sprite.y) + sprite.verticalOffset + sprite.scale * kLauncherHeight,
        sprite.y + (dy * 0.18 + dx * kLauncherAside) * sprite.scale };
    if (scene.map.blocksAttack({ sprite.x, sprite.y }, { from[0], from[2] })) {
        from[0] = sprite.x;
        from[2] = sprite.y;
    }
    const Plasma::Point toward{ x - from[0],
        scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj() * 0.7 - from[1], y - from[2] };
    const auto speed = shooter.missileSpeedCells * cell / (std::max)(1.0, std::hypot(toward[0], toward[1], toward[2]));
    plasma.bolts.push_back({ from, { toward[0] * speed, toward[1] * speed, toward[2] * speed },
        shooter.missileDamage, kPlasmaRangeCells * cell, shooter.spriteIndex, shooter.missileBlastCells });
}

// A missile follows the player, but it turns slowly: a step aside at the right moment is enough.
void Combat::steerMissile(const ActorScene& scene, Plasma::Bolt& missile, double deltaSeconds)
{
    const auto [x, y] = scene.player.getPosition();
    const Plasma::Point target{ x,
        scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj() * 0.7, y };
    const auto& velocity = missile.velocity;
    const auto speed = std::hypot(velocity[0], velocity[1], velocity[2]);
    const auto away = std::hypot(target[0] - missile.at[0], target[1] - missile.at[1], target[2] - missile.at[2]);
    if (speed <= 0.0 || away <= 1.0) {
        return;
    }
    double aligned = 0.0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        aligned += velocity[axis] / speed * (target[axis] - missile.at[axis]) / away;
    }
    const auto angle = std::acos(std::clamp(aligned, -1.0, 1.0));
    if (angle < 1.0e-4 || angle > kPi * 0.45) {
        return; // It has gone past.
    }
    const auto share = (std::min)(1.0, kMissileTurnPerSecond * deltaSeconds / angle);
    Plasma::Point turned{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        turned[axis] = std::lerp(velocity[axis] / speed, (target[axis] - missile.at[axis]) / away, share);
    }
    const auto length = std::hypot(turned[0], turned[1], turned[2]);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        missile.velocity[axis] = turned[axis] / length * speed;
    }
}

void Combat::updatePlasma(const ActorScene& scene, double deltaSeconds)
{
    if (deltaSeconds <= 0.0) {
        return;
    }
    plasma.advance(scene.map, deltaSeconds);
    crushUnderfoot(scene, deltaSeconds);
    const auto cell = averageCellSize(scene.map);
    struct Blast {
        Plasma::Point at;
        double damage;
        double radiusCells;
        std::optional<std::size_t> shooter;
    };
    std::vector<Blast> blasts;
    for (auto& bolt : plasma.bolts) {
        if (bolt.missile()) {
            steerMissile(scene, bolt, deltaSeconds);
            bolt.smokeSeconds -= deltaSeconds;
            if (bolt.smokeSeconds <= 0.0) {
                bolt.smokeSeconds = 0.05;
                plasma.smoke.push_back({ bolt.at });
            }
        }
        const auto from = bolt.at;
        const Plasma::Point to{ from[0] + bolt.velocity[0] * deltaSeconds,
            from[1] + bolt.velocity[1] * deltaSeconds, from[2] + bolt.velocity[2] * deltaSeconds };
        const auto length = std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
        bolt.at = to;
        bolt.remaining -= length;

        auto impact = plasma.trace(scene.map, from, to);
        auto share = impact ? impact->share : 1.0;
        SpriteActor* hurtActor = nullptr;
        RuntimeSpriteInfo* hurtProp = nullptr;
        bool hurtPlayer = false;
        // The nearest body whose circle the step enters.
        const auto reaches = [&](double x, double y, double radius) {
            const auto dx = to[0] - from[0], dy = to[2] - from[2];
            const auto ox = from[0] - x, oy = from[2] - y;
            const auto a = dx * dx + dy * dy, b = ox * dx + oy * dy, c = ox * ox + oy * oy - radius * radius;
            const auto root = b * b - a * c;
            const auto entry = c <= 0.0 ? 0.0 : a > 0.0 && root >= 0.0 ? (-b - std::sqrt(root)) / a : 2.0;
            if (entry < 0.0 || entry > share || (entry == share && impact)) {
                return false;
            }
            share = entry;
            return true;
        };
        const auto reachesSprite = [&](std::size_t index, double hitShare) {
            const auto* sprite = scene.sprites.get(index);
            return sprite && sprite->visible && index != bolt.shooter
                && reaches(sprite->x, sprite->y, hitRadius(*sprite, hitShare));
        };
        for (auto& actor : actors) {
            if (canBeHurt(actor) && reachesSprite(actor.spriteIndex, kActorHitShare)) {
                hurtActor = &actor;
            }
        }
        for (auto& info : props) {
            if (canBeBroken(info) && reachesSprite(info.spriteIndex, kPropHitShare)) {
                hurtProp = &info;
                hurtActor = nullptr;
            }
        }
        if (bolt.shooter && reaches(scene.player.getX(), scene.player.getY(), kPlasmaBodyCells * cell)) {
            hurtPlayer = true;
            hurtActor = nullptr;
            hurtProp = nullptr;
        }
        const bool body = hurtPlayer || hurtActor || hurtProp;
        if (!body && !impact) {
            if (bolt.missile() && bolt.remaining <= 0.0) {
                blasts.push_back({ bolt.at, bolt.damage, bolt.blastCells, bolt.shooter });
            }
            continue;
        }

        const auto damage = bolt.damage;
        const auto shooter = bolt.shooter;
        const Plasma::Point at{ from[0] + (to[0] - from[0]) * share,
            from[1] + (to[1] - from[1]) * share, from[2] + (to[2] - from[2]) * share };
        bolt.remaining = 0.0;
        if (!body && impact->outside) {
            continue;
        }
        if (!bolt.missile()) {
            plasma.burst(at, 0.0, bolt.color);
        }
        Sprite place;
        place.x = at[0];
        place.y = at[2];
        if (!body && impact->mark) {
            // From just in front of the wall, or the wall itself would silence it.
            place.x += impact->mark->normal[0] * 4.0;
            place.y += impact->mark->normal[2] * 4.0;
            const auto speed = std::hypot(bolt.velocity[0], bolt.velocity[1], bolt.velocity[2]);
            if (impact->glass) {
                hitGlass(scene, *impact, at, { bolt.velocity[0] / speed, bolt.velocity[1] / speed, bolt.velocity[2] / speed });
            }
            else if (!bolt.missile()) {
                impact->mark->color = bolt.color;
                plasma.burn(std::move(*impact->mark));
            }
        }
        if (bolt.missile()) {
            blasts.push_back({ { place.x, at[1], place.y }, damage, bolt.blastCells, shooter });
            continue;
        }
        if (const auto volume = static_cast<int>(std::lround(90.0 * m_sounds.gain(scene, place, ActorSounds::Kind::Shot)));
            volume > 0) {
            m_sounds.play(plasmaImpactSound, volume);
        }
        if (hurtPlayer) {
            m_player.takeDamage(damage);
        }
        else if (hurtProp) {
            damageProp(scene, *hurtProp, damage);
        }
        else if (hurtActor && shooter) {
            damageActor(scene, *hurtActor, *scene.sprites.get(hurtActor->spriteIndex), damage, { from[0], from[2] });
        }
        else if (hurtActor) {
            hitActor(scene, *hurtActor, damage);
        }
    }
    std::erase_if(plasma.bolts, [](const Plasma::Bolt& bolt) { return bolt.remaining <= 0.0; });
    for (const auto& blast : blasts) {
        plasma.burst(blast.at, blast.radiusCells * cell);
        blacken(scene, blast.at, blast.radiusCells);
        Sprite place;
        place.x = blast.at[0];
        place.y = blast.at[2];
        // An explosion is heard from behind a corner too.
        const auto away = std::hypot(place.x - scene.player.getX(), place.y - scene.player.getY()) / cell;
        const auto volume = (std::max)(m_sounds.gain(scene, place, ActorSounds::Kind::Shot), 0.45 * (std::max)(0.0, 1.0 - away / 14.0));
        if (volume > 0.02) {
            m_sounds.play(kExplosionSound, static_cast<int>(std::lround(100.0 * volume)));
        }
        const auto shooter = std::find_if(props.begin(), props.end(),
            [&](const RuntimeSpriteInfo& info) { return blast.shooter && info.spriteIndex == *blast.shooter; });
        RuntimeSpriteInfo source = shooter != props.end() ? *shooter : RuntimeSpriteInfo{};
        source.explosionDamage = blast.damage;
        source.explosionRadiusCells = blast.radiusCells;
        damageAround(scene, source, place.x, place.y, blast.shooter);
    }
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
    // A body that is still falling is saved where it lands.
    const auto [x, y] = actor.fall ? actor.fall->to : std::pair{ sprite->x, sprite->y };
    ledger.actors[actor.persistenceKey] = {
        x,
        y,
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
        actor.fall = BodyFall::plan(scene.map, sprite);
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
        destroyed->followsGround = source->followsGround;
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
        explosion->followsGround = source->followsGround;
        explosion->visible = !effectReplaced;
        explosion->blast = info.explodes();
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
        const auto cell = averageCellSize(scene.map);
        plasma.burst({ x, scene.map.groundHeightAt(x, y) + cell * 0.35, y }, cell * (std::max)(1.2, info.explosionScaleCells));
        blacken(scene, { x, scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * 0.35, y }, info.explosionRadiusCells);
        damageAround(scene, info, x, y);
    }
}

void Combat::damageAround(const ActorScene& scene, const RuntimeSpriteInfo& source, double x, double y,
    std::optional<std::size_t> shooter)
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
                || (shooter && distance > cellSize * 0.4 && scene.map.blocksAttack({ x, y }, { targetX, targetY }))
            ? 0.0
            : source.explosionDamage * std::clamp(1.0 - distance / cellSize / radiusCells, 0.0, 1.0);
    };

    for (auto& actor : actors) {
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!canBeHurt(actor) || !sprite || !sprite->visible || actor.spriteIndex == shooter) {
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
        if (&props[index] == &source || props[index].spriteIndex == shooter || !canBeBroken(props[index]) || !sprite || !sprite->visible) {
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
        if (++m_enemyShots % 2) {
            return;
        }
        // Not every bullet hits: some end on the walls behind the player.
        const auto muzzle = scene.map.groundHeightAt(shooterSprite.x, shooterSprite.y) + shooterSprite.verticalOffset + shooterSprite.scale * 0.6;
        const auto aside = cellSize * random(0.2, 0.55) * (random(-1.0, 1.0) < 0.0 ? -1.0 : 1.0) / (std::max)(1.0, std::hypot(dx, dy));
        const auto height = scene.map.groundHeightAt(playerX, playerY) + scene.map.getCellDy() * random(0.25, 0.75);
        markShot(scene, { shooterSprite.x, muzzle, shooterSprite.y },
            { dx - dy * aside, height - muzzle, dy + dx * aside }, kBulletRangeCells * cellSize);
    }
}

void Combat::updateMeleeAttacks(const ActorScene& scene)
{
    const auto cellSize = averageCellSize(scene.map);
    for (auto& actor : actors) {
        if (actor.rangedAttack || actor.attackDamage <= 0.0 || actor.dead
            || (actor.maxHealth > 0.0 && actor.health <= 0.0)) {
            continue;
        }
        auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || !sprite->visible) {
            continue;
        }
        const auto range = (std::max)(0.35, actor.stoppingDistanceCells + 0.1) * cellSize;
        const auto* clip = sprite->timedMeleeClip();
        using Swing = SpriteActor::Swing;
        if (clip && actor.swing != Swing::Ready) {
            // Consume the contact even if the player dodged or a door closed.
            if (actor.swing == Swing::Windup && sprite->animationTimeSeconds >= clip->meleeImpactSeconds) {
                actor.swing = Swing::Recovery;
                if (seesPlayer(scene, actor, *sprite, range)) {
                    m_sounds.playEffect(scene, actor, *sprite, kMeleeAttackSound, 75, ActorSounds::Kind::Local);
                    m_player.takeDamage(actor.attackDamage);
                }
            }
            if (sprite->animationTimeSeconds >= clip->seconds) {
                actor.swing = Swing::Ready;
            }
            continue;
        }
        if (actor.attackCooldownRemaining > 0.0
            || (actor.mind.enabled && (!actor.mind.engaged || actor.mind.pauseSeconds > 0.0))
            || !seesPlayer(scene, actor, *sprite, range)) {
            continue;
        }

        actor.attackCooldownRemaining = (std::max)(0.1, actor.attackCooldownSeconds);
        if (clip && sprite->animation("attack")) {
            actor.swing = Swing::Windup;
            actor.state = ActorState::Attacking;
            actor.mind.velocity = {};
            if (sprite->activeAnimation == "attack") {
                sprite->restartModelAttack();
            }
            else {
                sprite->setAnimation("attack");
            }
            m_sounds.playEvent(scene, *sprite, "attack", actor.soundStop.get_token());
            continue;
        }
        sprite->setAnimationOrFallback("attack", "idle");
        sprite->restartModelAttack();
        m_sounds.playEffect(scene, actor, *sprite, kMeleeAttackSound, 75, ActorSounds::Kind::Local);
        m_sounds.playEvent(scene, *sprite, "attack", actor.soundStop.get_token());
        m_player.takeDamage(actor.attackDamage);
    }
}

void Combat::updateLaunchers(const ActorScene& scene, double deltaSeconds)
{
    if (deltaSeconds <= 0.0) {
        return;
    }
    const auto cell = averageCellSize(scene.map);
    for (auto& actor : actors) {
        const auto& launcher = actor.launcher;
        if (launcher.damage <= 0.0 || launcher.muzzles.empty() || actor.dead || (actor.maxHealth > 0.0 && actor.health <= 0.0)) {
            continue;
        }
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || !sprite->visible) {
            continue;
        }
        actor.launcherSecondsRemaining = (std::max)(0.0, actor.launcherSecondsRemaining - deltaSeconds);
        const double x = scene.player.getX();
        const double y = scene.player.getY();
        // Who is near enough to bite does not shoot.
        if (actor.launcherSecondsRemaining > 0.0 || actor.swing != SpriteActor::Swing::Ready
            || (actor.mind.enabled && !actor.mind.engaged)
            || std::hypot(x - sprite->x, y - sprite->y) < (actor.stoppingDistanceCells + 0.5) * cell
            || !seesPlayer(scene, actor, *sprite, launcher.rangeCells * cell)) {
            continue;
        }
        const auto& [aside, up, ahead] = launcher.muzzles[actor.nextMuzzle % launcher.muzzles.size()];
        const auto dx = std::cos(sprite->facingRadians);
        const auto dy = std::sin(sprite->facingRadians);
        Plasma::Point from{ sprite->x + (dx * ahead - dy * aside) * sprite->scale,
            scene.map.groundHeightAt(sprite->x, sprite->y) + sprite->verticalOffset + sprite->scale * up,
            sprite->y + (dy * ahead + dx * aside) * sprite->scale };
        if (scene.map.blocksAttack({ sprite->x, sprite->y }, { from[0], from[2] })) {
            from[0] = sprite->x;
            from[2] = sprite->y;
        }
        const Plasma::Point toward{ x - from[0],
            scene.map.groundHeightAt(x, y) + scene.map.getCellDy() * scene.player.getCenterProj() * 0.8 - from[1], y - from[2] };
        const auto speed = (std::max)(1.0, launcher.speedCells) * cell / (std::max)(1.0, std::hypot(toward[0], toward[1], toward[2]));
        plasma.bolts.push_back({ .at = from, .velocity = { toward[0] * speed, toward[1] * speed, toward[2] * speed },
            .damage = launcher.damage, .remaining = kPlasmaRangeCells * cell, .shooter = actor.spriteIndex, .color = launcher.color });
        m_sounds.playEffect(scene, actor, *sprite, plasmaFireSound, 80, ActorSounds::Kind::Shot);
        actor.nextMuzzle = (actor.nextMuzzle + 1) % launcher.muzzles.size();
        actor.launcherSecondsRemaining = actor.nextMuzzle ? kVolleyGapSeconds : (std::max)(0.3, launcher.intervalSeconds);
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
        actor.missileSecondsRemaining = (std::max)(0.0, actor.missileSecondsRemaining - deltaSeconds);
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
        // Never so near that the blast would reach the shooter too.
        if (actor.missileDamage > 0.0 && actor.missileSecondsRemaining <= 0.0 && actor.attackBurstShotsRemaining == (std::max)(1, actor.attackBurstShots)
            && std::hypot(scene.player.getX() - sprite->x, scene.player.getY() - sprite->y) > (actor.missileBlastCells + 1.0) * cellSize) {
            if (!m_sounds.playEvent(scene, *sprite, "attack", actor.shotStop.get_token(), ActorSounds::Kind::Shot)) {
                m_sounds.playEffect(scene, actor, *sprite, plasmaFireSound, 80, ActorSounds::Kind::Shot);
            }
            launchMissile(scene, actor, *sprite);
            actor.missileSecondsRemaining = actor.missileIntervalSeconds;
            actor.attackBurstShotsRemaining = 0;
            actor.attackHoldSecondsRemaining = 0.5;
            actor.attackCooldownRemaining = 1.1;
            continue;
        }
        const bool flies = actor.projectileSpeedCells > 0.0;
        if (flies) {
            m_sounds.playEffect(scene, actor, *sprite, plasmaFireSound, 80, ActorSounds::Kind::Shot);
        }
        else if (!m_sounds.playEvent(scene, *sprite, "attack", actor.shotStop.get_token(), ActorSounds::Kind::Shot)) {
            m_sounds.playEffect(scene, actor, *sprite, rangedAttackSound, 70, ActorSounds::Kind::Shot);
        }
        flies ? launchEnemyPlasma(scene, actor, *sprite) : shootAtPlayer(scene, actor, *sprite);

        --actor.attackBurstShotsRemaining;
        actor.attackHoldSecondsRemaining = std::clamp(actor.attackCooldownSeconds * 0.45, 0.12, 0.35);
        actor.attackCooldownRemaining = (std::max)(0.1,
            actor.attackBurstShotsRemaining > 0 ? actor.attackCooldownSeconds : actor.attackBurstPauseSeconds);
    }
}
