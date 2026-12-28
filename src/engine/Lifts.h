// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Instruments.h"
#include "Pickups.h"
#include "SceneLoader.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

class Player;
class WorldMap;

// A way from one level to another, taken from a trigger cell.
struct LayerTransition {
    std::string fromLayer;
    std::string toLayer;
    std::string requiredKey;
    std::string triggerBlockId;
    int triggerRow = -1;
    int triggerColumn = -1;
    bool hasTriggerCell = false; // Otherwise every cell with the trigger block works.
    double waitSeconds = 1.5;
    SceneLoader::PlayerStart targetPlayerStart;
    bool hasTargetPlayerStart = false;
    double automaticSeconds = 0.0; // The whole level travels, like a train, and arrives by itself.
    bool oneWay = false; // Through a passage. A lost life starts again from the arrival.
};

// A corridor from one level to the next, without a way back. Both levels show it, turned the same way.
// Once the player is inside, the door behind closes and the next level takes the place of this one.
struct Passage {
    std::string fromLayer;
    std::string toLayer;
    int row = 0; // The cells between the two doors.
    int column = 0;
    int rows = 1;
    int columns = 1;
    int entranceRow = -1; // The door to close.
    int entranceColumn = -1;
    int arrivalRow = 0; // Where the same cells begin in the next level.
    int arrivalColumn = 0;

    bool contains(int cellRow, int cellColumn) const noexcept
    {
        return cellRow >= row && cellRow < row + rows && cellColumn >= column && cellColumn < column + columns;
    }
};

SceneLoader::PlayerStart readPlayerStart(const nlohmann::json& node, const SceneLoader::PlayerStart& fallback);

// The lifts of a world: the floor choice, the ride and the shaking cabin.
class Lifts {
public:
    // The floor list, shown while the player stands in an open lift.
    struct Panel {
        bool visible = false;
        int row = -1;
        int column = -1;
        std::uint8_t blockId = 0;
        std::vector<std::size_t> transitionIndices;
        std::size_t selectedIndex = 0; // In layerOrder().
    };

    struct Ride {
        LayerTransition transition;
        int row = -1;
        int column = -1;
        double elapsedSeconds = 0.0;
        double boardingSeconds = 0.0;
    };

    struct Update {
        bool panelOpened = false;
        // The caller loads transition.toLayer at its player start and then calls arrive().
        std::optional<LayerTransition> arrival;
    };

    void load(const nlohmann::json& world);

    // Ends any floor choice or ride. Standing in a lift opens its panel again.
    void reset() noexcept;

    const std::vector<LayerTransition>& transitions() const noexcept { return m_transitions; }
    const Passage* passageFrom(const std::string& layer) const noexcept; // The first one, or null.
    const std::map<std::string, std::string>& layerNames() const noexcept { return m_layerNames; }
    const std::vector<std::string>& layerOrder() const noexcept { return m_layerOrder; } // As in the file.
    std::string displayName(const std::string& layer) const;

    bool startsAt(const std::string& layer, const WorldMap& map, int row, int column) const;

    const Panel& panel() const noexcept { return m_panel; }
    const std::optional<Ride>& ride() const noexcept { return m_ride; }
    bool shaking() const noexcept { return m_shake.has_value(); }

    // The route from the open panel to a level. Prefers one that the player can open.
    const LayerTransition* routeTo(const std::string& layer, const PlayerKit& kit) const;

    void moveSelection(int offset) noexcept;
    // Departs, or returns the message that explains why not. Choosing the current level closes the panel.
    std::string selectFloor(std::size_t floor, const std::string& currentLayer, const PlayerKit& kit);
    void cancelSelection() noexcept;

    // Call it at every simulation step. Passengers that are still boarding delay the ride a little.
    Update update(const std::string& currentLayer, Player& player, WorldMap& map,
        double deltaSeconds, bool passengersBoarding = false);

    // What the instruments of a train show. A level without a journey is a stop.
    void measure(const std::string& currentLayer, InstrumentReadings& readings) const;

    // Opens the lift door at the destination. The shake goes on around the new view.
    void arrive(const LayerTransition& transition, WorldMap& map) noexcept;

private:
    struct Shake {
        double elapsedSeconds = 0.0;
        double totalSeconds = 0.0;
        double strength = 1.0;
        struct View {
            int slope = 0;
            double centerProj = 0.5;
        };
        std::optional<View> rest; // The view without the shake.
    };

    std::optional<LayerTransition> travel(const std::string& currentLayer, const Player& player,
        const WorldMap& map, double deltaSeconds);
    std::optional<LayerTransition> cross(const std::string& currentLayer, const Player& player,
        WorldMap& map, double deltaSeconds) const;
    void shakeView(Player& player, double deltaSeconds);
    std::vector<std::size_t> transitionsAt(const std::string& layer, int row, int column, std::uint8_t block) const;

    std::vector<LayerTransition> m_transitions;
    std::vector<LayerTransition> m_journeys; // The automatic ones.
    double m_journeySeconds = 0.0;
    std::vector<Passage> m_passages;
    std::map<std::string, std::string> m_layerNames;
    std::vector<std::string> m_layerOrder;
    Panel m_panel;
    std::optional<Ride> m_ride;
    std::optional<Shake> m_shake;
    bool m_armed = true; // False until the player steps out of the lift just used.
};
