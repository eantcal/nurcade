// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "ActorSounds.h"
#include "ActorSystem.h"
#include "Difficulty.h"
#include "Plasma.h"
#include "PlayerLife.h"
#include "Portals.h"
#include "SceneLoader.h"
#include "Sprite.h"
#include "SpriteLooks.h"

#include <cstddef>
#include <map>
#include <set>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

class ViewWeapon;

inline constexpr std::size_t kInvalidSpriteIndex = static_cast<std::size_t>(-1);

// Gameplay data of one placed sprite: a pickup, a breakable prop or an actor.
struct RuntimeSpriteInfo {
    std::size_t spriteIndex = 0;
    std::string name;
    std::string spriteSet;
    std::string layerId;
    std::string persistenceKey;
    std::string keyId;
    std::string pickupWeapon;
    std::string portal; // Name of the sprite that keeps this one's passage open.
    bool carrier = false; // An enemy that carries pickupWeapon. Its body gives it up.
    double pickupHealth = 0.0;
    bool unlocksMap = false;
    bool savePoint = false;
    std::string recording;
    bool fixed = false; // Stays where it is after the player has used it.
    bool explosive = false;
    double explosiveHitPoints = 45.0;
    double explosiveHealth = 45.0;
    double explosionRadiusCells = 0.0;
    double explosionDamage = 0.0;
    double explosionScaleCells = 1.5;
    std::string explosionSpriteSet;
    std::string destroyedSpriteSet;
    double destroyedScaleCells = 0.55;
    std::string damageResponseType;
    std::string damageEffectAnimation;
    std::string damageEffectSound;
    std::size_t explosionSpriteIndex = kInvalidSpriteIndex;
    std::size_t destroyedSpriteIndex = kInvalidSpriteIndex;
    bool shatters = false; // An enemy that leaves pieces instead of a body.
    bool explosionActive = false;
    double explosionElapsedSeconds = 0.0;
    double explosionDurationSeconds = 0.0;
    bool consumed = false;
    bool blocksPlayer = false;

    bool breakable() const noexcept { return explosive || !damageResponseType.empty(); }
    bool explodes() const;
};

struct RuntimeActorState {
    double x = 0.0;
    double y = 0.0;
    double facingRadians = 0.0;
    double health = 0.0;
    bool dead = false;
    bool visible = true;
    bool deathAnimationStarted = false;
};

// What happened to the sprites of every level visited so far, by persistence key.
struct SpriteLedger {
    std::map<std::string, bool> consumed;
    std::map<std::string, bool> exploded;
    std::map<std::string, double> propHealth;
    std::map<std::string, RuntimeActorState> actors;
    std::set<std::string> visitedLayers;
    std::set<std::string> openPortals; // Sources of the passages opened so far.
    std::set<std::string> brokenGlass; // Level, row and column of every broken window.
    std::set<std::string> crushed; // Level and number of every object that somebody has stepped on.
    bool captiveFreed = false; // The person to rescue follows the player.
};

// Actors move or fight. Everything else stays where it was placed.
bool isActorInstance(const SceneLoader::SpriteInstance& instance) noexcept;

std::string runtimeSpritePersistenceKey(
    const std::string& worldPath,
    const std::string& layerId,
    const SceneLoader::SpriteInstance& instance);

// "green", "blue", "red", "yellow" or empty.
std::string keyIdFromSpriteIdentity(const std::string& name, const std::string& spriteSet);

// Enemies, breakable props and the damage they exchange with the player.
class Combat {
public:
    static constexpr const char* rangedAttackSound =
        "weapons/submachine_gun/sounds/machine_gun_burst_dry_close.wav";

    static constexpr const char* plasmaFireSound = "weapons/plasma_gun/sounds/fire.wav";
    static constexpr const char* plasmaImpactSound = "weapons/plasma_gun/sounds/impact.wav";

    static constexpr const char* glassBreakSound = "effects/breaking/glass-break.wav";
    static constexpr const char* glassCrackSound = "effects/breaking/glass-crack.wav";

    static constexpr const char* wadingSound = "effects/wading.wav";

    Combat(PlayerLife& player, ActorSounds& sounds) noexcept
        : m_player(player)
        , m_sounds(sounds)
    {
    }
    Combat(const Combat&) = delete;
    Combat& operator=(const Combat&) = delete;

    std::vector<SpriteActor> actors;
    std::vector<RuntimeSpriteInfo> props;
    SpriteLedger ledger;
    Difficulty difficulty = Difficulty::Commander; // Set it before the level is loaded.
    Plasma plasma; // Belongs to the current level.

    ActorSounds& sounds() noexcept { return m_sounds; }

    // Leaves the current level. The ledger is kept.
    void clear();

    // Adds a placed sprite, its explosion and debris, and its actor if it moves or fights.
    // Applies what the ledger remembers about it. Returns nothing when its sprite set is unknown.
    std::optional<std::size_t> spawn(
        const SceneLoader::SpriteInstance& instance,
        const SpriteLooks& looks,
        const WorldMap& map,
        SpriteCollection& sprites,
        double cellSize,
        const std::string& worldPath,
        const std::string& activeLayerId);

    // Call it when the level is ready. The windows broken before are broken again.
    void enterLevel(WorldMap& map, const std::string& layer);

    // Positions of live actors, which keep doors open.
    std::vector<std::pair<double, double>> actorPositions(const SpriteCollection& sprites) const;

    // Moves the enemies and lets them attack. Call it only while the player is alive.
    // flashlight says whether the player has the light on. It draws the enemies that it meets.
    void update(const ActorScene& scene, double deltaSeconds, bool flashlight = false);

    // Animates every sprite that update() does not animate itself.
    void advanceAnimations(SpriteCollection& sprites, double deltaSeconds);

    void alertActors(const ActorScene& scene, const ViewWeapon& weapon);
    // Enemies in the beam of the flashlight come to see who holds it.
    void lureActors(const ActorScene& scene, double deltaSeconds);
    // True when the shot hurts something at once. Plasma does it later.
    bool firePlayerWeapon(const ActorScene& scene, const ViewWeapon& weapon);

    void damageProp(const ActorScene& scene, RuntimeSpriteInfo& info, double damage);

    // A wave spreads from the player over the whole level and kills every enemy. Nobody attacks meanwhile.
    void startPurge(const ActorScene& scene);
    bool purging() const noexcept { return m_purge.has_value(); }
    // Nobody moves or shoots for a while.
    void startTruce(double seconds) noexcept { m_truceSeconds = seconds; }
    bool truce() const noexcept { return m_truceSeconds > 0.0; }

    void applyActorState(SpriteActor& actor, Sprite& sprite, const RuntimeActorState& state) const;
    void syncActorStates(const SpriteCollection& sprites);
    void syncPropStates();
    void markConsumed(const RuntimeSpriteInfo& info);

    // True when the player can take the weapon: it lies on the floor or its carrier is dead.
    bool offersWeapon(const RuntimeSpriteInfo& info) const noexcept;

private:
    void storeActorState(const SpriteCollection& sprites, const SpriteActor& actor);
    // The hit comes from a point of the level, and pushes the body away from it.
    void damageActor(const ActorScene& scene, SpriteActor& actor, Sprite& sprite, double damage,
        std::pair<double, double> origin);
    void killActor(const ActorScene& scene, SpriteActor& actor, Sprite& sprite);
    // Leaves the pieces of an enemy whose model has debris. False when it has none.
    bool shatter(const ActorScene& scene, SpriteActor& actor, Sprite& sprite);
    void explode(const ActorScene& scene, RuntimeSpriteInfo& info);
    // Walls stop the blast of a missile, which spares its shooter.
    void damageAround(const ActorScene& scene, const RuntimeSpriteInfo& source, double x, double y,
        std::optional<std::size_t> shooter = {});
    void shootAtPlayer(const ActorScene& scene, SpriteActor& shooter, const Sprite& shooterSprite);
    // The actor or the breakable prop under the sights.
    struct Target {
        SpriteActor* actor = nullptr;
        RuntimeSpriteInfo* prop = nullptr;
    };
    Target aimedTarget(const ActorScene& scene, double range, bool precise = false);
    void hitActor(const ActorScene& scene, SpriteActor& actor, double damage);
    // Follows a bullet that hits nobody to the wall or the window where it ends.
    void markShot(const ActorScene& scene, Plasma::Point from, Plasma::Point direction, double range, bool bullet = true);
    // True when the pane falls to pieces. The direction is that of the shot.
    bool hitGlass(const ActorScene& scene, const Plasma::Impact& impact, const Plasma::Point& at, const Plasma::Point& direction);
    // An explosion blackens what is around it and breaks the windows.
    void blacken(const ActorScene& scene, const Plasma::Point& at, double radiusCells);
    double random(double low, double high);
    struct Purge {
        std::pair<double, double> center;
        double seconds = 0.0;
        double nextSparks = 0.0;
    };
    void updatePurge(const ActorScene& scene, double deltaSeconds);
    std::optional<Purge> m_purge;
    double m_truceSeconds = 0.0;
    static constexpr double kPurgeCellsPerSecond = 6.5;
    static constexpr double kPurgeRestSeconds = 2.5; // After the wave has left the level.
    void launchPlayerPlasma(const ActorScene& scene, const ViewWeapon& weapon);
    void launchEnemyPlasma(const ActorScene& scene, const SpriteActor& shooter, const Sprite& sprite);
    void launchMissile(const ActorScene& scene, const SpriteActor& shooter, const Sprite& sprite);
    void steerMissile(const ActorScene& scene, Plasma::Bolt& missile, double deltaSeconds);
    void updateWading(const ActorScene& scene, double deltaSeconds);
    void updatePlasma(const ActorScene& scene, double deltaSeconds);
    void crushUnderfoot(const ActorScene& scene, double deltaSeconds);
    void updateMeleeAttacks(const ActorScene& scene);
    void updateRangedAttacks(const ActorScene& scene, double deltaSeconds);
    void updateLaunchers(const ActorScene& scene, double deltaSeconds);

    ActorSystem m_actorSystem;
    Portals m_portals;
    PlayerLife& m_player;
    ActorSounds& m_sounds;
    WorldMap* m_map = nullptr; // The current level.
    std::string m_layer;
    unsigned m_enemyShots = 0;
    std::minstd_rand m_random;
    double m_wadingDamage = 0.0; // Less than a point, not taken yet.
};
