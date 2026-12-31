// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Combat.h"
#include "Recording.h"
#include "Voice.h"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

class Lifts;
struct PlayerKit;

// The cell that ends the mission, and the key it asks for.
struct GameGoal {
    std::string layerId;
    std::string requiredKey;
    int row = -1; // The first one.
    int rows = 1;
    int column = -1;
    bool configured = false;
};

// The story of a world, from its "mission" object. Without one the world plays by the classic rules.
struct MissionPlan {
    std::string title;
    std::vector<std::string> briefing; // Lines of text, shown at the start.
    std::string nodeSpriteSet; // The goal opens once every prop of this set is destroyed.
    std::string exitName; // The goal on the status panel.
    std::string exitObjective; // What the player has to do there.
    std::string completionTitle = "MISSION COMPLETE";
    std::string nextWorld; // A file next to this one, or empty when the story ends here.
    std::string nextWorldPrompt;
    std::string firstWorld; // Where a new mission starts, when that is not this world.
    // The person to rescue, named by a sprite "mission_captive". The goal opens once they are free.
    std::string captiveName = "the captive";
    std::string captiveThanks = "Thank you. I will stay close to you.";
    Voice captiveVoice = Voice::Captive;
    // What the guide says once, when the player gets near a place and can see it.
    struct Remark {
        std::string layerId;
        double xCell = 0.0;
        double yCell = 0.0;
        double radiusCells = 2.0;
        std::string text;
    };
    std::vector<Remark> remarks;
    bool purge = false; // The goal kills every enemy of its level before the mission ends.
    std::string purgeMessage;
    std::string purgeSound; // Relative to the world.
    // Something is heard at the goal, and the enemies stand still for that time before the mission ends.
    double endingSeconds = 0.0;
    std::string endingMessage;
    std::string endingSound; // Relative to the world.
    bool restartOnDeath = false; // Any number of attempts, from the entrance or the latest passage. No recovery stations.
    bool losesWeapons = false; // Those of the previous world stay behind.
};

enum class GoalState {
    Away,
    Locked, // The player is there too early.
    Reached
};

struct Captive {
    std::string layerId;
    double xCell = 0.0;
    double yCell = 0.0;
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
    int totalNodes = 0;
    int destroyedNodes = 0;
    int totalSectors = 0; // Levels of the world.
    int exploredSectors = 0;
    int totalCaptives = 0;
    int freedCaptives = 0;
    std::string neededRecording; // What the player still has to find, as an objective. Empty when there is nothing.

    int remainingNodes() const noexcept { return totalNodes - destroyedNodes; }
    bool goalOpen() const noexcept { return remainingNodes() <= 0 && freedCaptives >= totalCaptives && neededRecording.empty(); }
};

// What a world asks of the player, on all of its levels.
class Mission {
public:
    void load(const std::string& worldPath, const nlohmann::json& world, Difficulty difficulty = Difficulty::Commander);

    const GameGoal& goal() const noexcept { return m_goal; }
    const MissionPlan& plan() const noexcept { return m_plan; }
    const std::optional<Captive>& captive() const noexcept { return m_captive; }

    const Recording* recording(const std::string& id) const; // Null when the world has none of that name.
    // The first recording that the mission needs and nobody has heard. Null once there is none.
    struct RecordingPlace {
        std::string id;
        std::string persistenceKey;
        std::string layerId;
        double xCell = 0.0;
        double yCell = 0.0;
    };
    const RecordingPlace* nextRecording(const Combat& combat) const;
    bool nodesKnown(const Combat& combat) const; // Some recording may have to tell about them first.
    bool hasStatus() const noexcept { return m_captive || !m_plan.nodeSpriteSet.empty(); } // For drawMissionStatus().
    const std::map<std::string, std::string>& keyLayers() const noexcept { return m_keyLayers; } // By key.

    // Counts the current level as it is and the others as the ledger remembers them.
    GameCompletionStats stats(const Combat& combat) const;

    GoalState goalState(const std::string& layer, int row, int column,
        const PlayerKit& kit, const Combat& combat) const;

    // A level where nodes are left, the current one if possible. Empty when they are all destroyed.
    std::string nodeLayer(const std::string& currentLayer, const Combat& combat) const;

    // The next thing to do, or empty for worlds without a goal.
    std::string objective(const PlayerKit& kit, const Lifts& lifts, const Combat& combat) const;

private:
    struct Scope {
        bool enemies = true;
        bool keys = true;
        bool items = true;
        bool props = true;
        Difficulty difficulty = Difficulty::Commander;
    };
    void addSprites(const std::string& worldPath, const std::string& layerId,
        const nlohmann::json& node, const Scope& scope);

    struct Node {
        std::string persistenceKey;
        std::string layerId;
    };

    int remainingNodes(const Combat& combat) const;

    GameGoal m_goal;
    MissionPlan m_plan;
    std::optional<Captive> m_captive;
    std::map<std::string, std::string> m_keyLayers;
    // Persistence keys.
    std::vector<std::string> m_enemies;
    std::map<std::string, std::string> m_portals; // What keeps the passage of an enemy open.
    std::vector<std::string> m_keys;
    std::vector<std::string> m_items;
    std::vector<std::string> m_props;
    std::vector<Node> m_nodes;
    Recordings m_recordings;
    std::vector<RecordingPlace> m_neededRecordings;
    std::vector<std::string> m_layers;
};
