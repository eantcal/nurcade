// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Arsenal.h"
#include "Combat.h"
#include "Pickups.h"
#include "PlayerLife.h"

#include <cstddef>
#include <map>
#include <string>

class Player;
class SpriteCollection;
class WorldMap;

// Everything that a game in progress changes.
struct GameProgress {
    Player& player;
    WorldMap& map;
    SpriteCollection& sprites;
    Combat& combat;
    PlayerLife& life;
    PlayerKit& kit;
    Arsenal& arsenal;
};

// The progress that the player gets back after losing a life.
struct GameCheckpoint {
    bool valid = false;
    std::string layerId;
    double playerX = 0.0;
    double playerY = 0.0;
    int playerAlpha = 0;
    int playerSlope = 0;
    double playerCenterProj = 0.5;
    PlayerCombatStats combatStats;
    PlayerKit kit;
    SpriteLedger ledger;
    Arsenal::State weapons;

    static GameCheckpoint take(const std::string& layerId, const GameProgress& progress);
    // After a passage. There is no way back to look for a first aid kit, so nobody restarts badly hurt.
    static GameCheckpoint takeAfterPassage(const std::string& layerId, const GameProgress& progress);

    // The caller has loaded layerId. The guide sprite stays hidden.
    void restore(const GameProgress& progress, std::size_t guideSprite = kInvalidSpriteIndex) const;
};

// The recovery stations, which offer to take a checkpoint when there is something new to save.
class SavePoints {
public:
    struct Panel {
        bool visible = false;
        std::string persistenceKey;
        std::string stateSignature;
    };

    const Panel& panel() const noexcept { return m_panel; }

    // Call it at every step while the player is alive. Returns true when the panel opens.
    bool update(const Player& player, const WorldMap& map, const SpriteCollection& sprites,
        const Combat& combat, const PlayerKit& kit, const Arsenal& arsenal, int killedEnemies);

    void confirm(); // The caller takes the checkpoint.
    void cancel() noexcept { m_panel.visible = false; }
    void reset() { *this = {}; }

private:
    Panel m_panel;
    std::string m_prompted; // The station that has already asked, until the player leaves it.
    std::map<std::string, std::string> m_saved; // The state saved at every station.
};
