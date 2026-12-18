// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Combat.h"

#include <nlohmann/json.hpp>

#include <map>
#include <string>
#include <vector>

class Lifts;
struct PlayerKit;

// The cell that ends the mission, and the key it asks for.
struct GameGoal {
    std::string layerId;
    std::string requiredKey;
    int row = -1;
    int column = -1;
    bool configured = false;
};

struct GameCompletionStats {
    int totalEnemies = 0;
    int killedEnemies = 0;
    int totalKeys = 0;
    int collectedKeys = 0;
    int totalItems = 0;
    int acquiredItems = 0;
    int totalDestructibleProps = 0;
    int destroyedProps = 0;
};

// What a world asks of the player, on all of its levels.
class Mission {
public:
    void load(const std::string& worldPath, const nlohmann::json& world);

    const GameGoal& goal() const noexcept { return m_goal; }
    const std::map<std::string, std::string>& keyLayers() const noexcept { return m_keyLayers; } // By key.

    // Counts the current level as it is and the others as the ledger remembers them.
    GameCompletionStats stats(const Combat& combat) const;

    // The next thing to do, or empty for worlds without a goal.
    std::string objective(const PlayerKit& kit, const Lifts& lifts) const;

private:
    struct Scope {
        bool enemies = true;
        bool keys = true;
        bool items = true;
        bool props = true;
    };
    void addSprites(const std::string& worldPath, const std::string& layerId,
        const nlohmann::json& node, const Scope& scope);

    GameGoal m_goal;
    std::map<std::string, std::string> m_keyLayers;
    // Persistence keys.
    std::vector<std::string> m_enemies;
    std::vector<std::string> m_keys;
    std::vector<std::string> m_items;
    std::vector<std::string> m_props;
};
