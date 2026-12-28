// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Lifts.h"

#include "JsonFields.h"
#include "Player.h"
#include "WorldMap.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <utility>

namespace {

constexpr double kShakeAfterRideSeconds = 1.1;
constexpr double kLongestBoardingSeconds = 1.0;

// One or two hexadecimal digits.
std::optional<std::uint8_t> parseBlockId(const std::string& text)
{
    std::uint8_t value = 0;
    const auto* end = text.data() + text.size();
    const auto [parsed, error] = std::from_chars(text.data(), end, value, 16);
    return error == std::errc{} && parsed == end && text.size() <= 2 ? std::optional(value) : std::nullopt;
}

// The next level shows the same surroundings, so the player stays where they are, some cells away.
SceneLoader::PlayerStart samePlace(const Player& player, const WorldMap& map, int rows = 0, int columns = 0)
{
    const auto ray = (player.getAlpha() + player.degHalfVisual()) % player.deg360();
    return {
        static_cast<double>(player.getX()) / map.getCellDx() + columns,
        static_cast<double>(player.getY()) / map.getCellDy() + rows,
        ray * 360.0 / player.deg360()
    };
}

std::optional<Passage> readPassage(const nlohmann::json& entry, const LayerTransition& transition)
{
    const auto node = entry.find("passage");
    if (node == entry.end() || !node->is_object()) {
        return std::nullopt;
    }
    Passage passage{ transition.fromLayer, transition.toLayer };
    passage.row = readJsonInt(*node, "row", -1);
    passage.column = readJsonInt(*node, "column", -1);
    passage.rows = readJsonInt(*node, "rows", 1);
    passage.columns = readJsonInt(*node, "columns", 1);
    if (const auto door = node->find("entrance"); door != node->end() && door->is_object()) {
        passage.entranceRow = readJsonInt(*door, "row", -1);
        passage.entranceColumn = readJsonInt(*door, "column", -1);
    }
    passage.arrivalRow = passage.row;
    passage.arrivalColumn = passage.column;
    if (const auto arrival = node->find("arrival"); arrival != node->end() && arrival->is_object()) {
        passage.arrivalRow = readJsonInt(*arrival, "row", passage.row);
        passage.arrivalColumn = readJsonInt(*arrival, "column", passage.column);
    }
    return passage.row >= 0 && passage.column >= 0 ? std::optional(std::move(passage)) : std::nullopt;
}

} // namespace

SceneLoader::PlayerStart readPlayerStart(const nlohmann::json& node, const SceneLoader::PlayerStart& fallback)
{
    return {
        readJsonDouble(node, "xCell", fallback.xCell),
        readJsonDouble(node, "yCell", fallback.yCell),
        readJsonDouble(node, "facingDegrees", fallback.facingDegrees)
    };
}

void Lifts::load(const nlohmann::json& world)
{
    *this = {};
    const auto list = [&world](const char* name) -> const nlohmann::json& {
        static const auto nothing = nlohmann::json::array();
        const auto node = world.find(name);
        return node != world.end() && node->is_array() ? *node : nothing;
    };
    for (const auto& layer : list("layers")) {
        const auto id = readJsonString(layer, "id", {});
        if (!id.empty() && m_layerNames.try_emplace(id, readJsonString(layer, "name", id)).second) {
            m_layerOrder.push_back(id);
        }
    }
    if (m_layerOrder.empty()) {
        return;
    }

    const auto start = world.find("playerStart");
    const auto defaultStart = start == world.end() ? SceneLoader::PlayerStart{} : readPlayerStart(*start, {});
    for (const auto& entry : list("layerTransitions")) {
        LayerTransition transition;
        transition.fromLayer = readJsonString(entry, "fromLayer", {});
        transition.toLayer = readJsonString(entry, "toLayer", {});
        transition.requiredKey = readJsonString(entry, "requiredKey", {});
        transition.triggerBlockId = readJsonString(entry, "triggerBlockId", {});
        transition.waitSeconds = readJsonDouble(entry, "waitSeconds", 1.5);
        if (const auto trigger = entry.find("trigger"); trigger != entry.end() && trigger->is_object()) {
            if (transition.triggerBlockId.empty()) {
                transition.triggerBlockId = readJsonString(*trigger, "blockId", {});
            }
            transition.triggerRow = readJsonInt(*trigger, "row", -1);
            transition.triggerColumn = readJsonInt(*trigger, "column", -1);
            transition.hasTriggerCell = transition.triggerRow >= 0 && transition.triggerColumn >= 0;
        }
        if (const auto target = entry.find("targetPlayerStart"); target != entry.end() && target->is_object()) {
            transition.targetPlayerStart = readPlayerStart(*target, defaultStart);
            transition.hasTargetPlayerStart = true;
        }
        transition.automaticSeconds = readJsonDouble(entry, "automaticSeconds", 0.0);
        if (auto passage = readPassage(entry, transition);
            passage && !transition.fromLayer.empty() && !transition.toLayer.empty()) {
            m_passages.push_back(std::move(*passage));
        }
        else if (transition.automaticSeconds > 0.0 && !transition.fromLayer.empty() && !transition.toLayer.empty()) {
            m_journeys.push_back(std::move(transition));
        }
        else if (!transition.fromLayer.empty() && !transition.toLayer.empty() && !transition.triggerBlockId.empty()) {
            m_transitions.push_back(std::move(transition));
        }
    }
    for (const auto& journey : m_journeys) {
        std::erase(m_layerOrder, journey.fromLayer);
    }
}

void Lifts::reset() noexcept
{
    m_panel = {};
    m_ride.reset();
    m_shake.reset();
    m_journeySeconds = 0.0;
    m_armed = true;
}

std::string Lifts::displayName(const std::string& layer) const
{
    const auto name = m_layerNames.find(layer);
    return name != m_layerNames.end() && !name->second.empty() ? name->second : "Uncharted destination";
}

std::vector<std::size_t> Lifts::transitionsAt(
    const std::string& layer, int row, int column, std::uint8_t block) const
{
    std::vector<std::size_t> matches;
    for (std::size_t index = 0; index < m_transitions.size(); ++index) {
        const auto& transition = m_transitions[index];
        if (transition.fromLayer == layer
            && (!transition.hasTriggerCell
                || (transition.triggerRow == row && transition.triggerColumn == column))
            && parseBlockId(transition.triggerBlockId) == block) {
            matches.push_back(index);
        }
    }
    return matches;
}

bool Lifts::startsAt(const std::string& layer, const WorldMap& map, int row, int column) const
{
    return !transitionsAt(layer, row, column, map.blockIdAt(row, column)).empty();
}

const LayerTransition* Lifts::routeTo(const std::string& layer, const PlayerKit& kit) const
{
    const LayerTransition* locked = nullptr;
    for (const auto index : m_panel.transitionIndices) {
        const auto& transition = m_transitions[index];
        if (transition.toLayer == layer) {
            if (kit.opens(transition.requiredKey)) {
                return &transition;
            }
            locked = &transition;
        }
    }
    return locked;
}

void Lifts::moveSelection(int offset) noexcept
{
    const auto count = static_cast<int>(m_layerOrder.size());
    if (m_panel.visible && count > 0) {
        const auto selected = (static_cast<int>(m_panel.selectedIndex) + offset) % count;
        m_panel.selectedIndex = static_cast<std::size_t>(selected < 0 ? selected + count : selected);
    }
}

std::string Lifts::selectFloor(std::size_t floor, const std::string& currentLayer, const PlayerKit& kit)
{
    if (!m_panel.visible || floor >= m_layerOrder.size()) {
        return {};
    }
    m_panel.selectedIndex = floor;
    const auto& layer = m_layerOrder[floor];
    if (layer == currentLayer) {
        cancelSelection();
        return {};
    }
    const auto* route = routeTo(layer, kit);
    if (!route) {
        return "No direct route to " + displayName(layer);
    }
    if (!kit.opens(route->requiredKey)) {
        return "Access denied: " + route->requiredKey + " key required";
    }
    m_ride = Ride{ *route, m_panel.row, m_panel.column };
    m_ride->transition.waitSeconds = std::max(0.0, route->waitSeconds);
    m_shake = Shake{ .totalSeconds = m_ride->transition.waitSeconds + kShakeAfterRideSeconds };
    cancelSelection();
    return {};
}

void Lifts::cancelSelection() noexcept
{
    m_panel = {};
    m_armed = false;
}

void Lifts::shakeView(Player& player, double deltaSeconds)
{
    if (!m_shake) {
        return;
    }
    auto& shake = *m_shake;
    if (!shake.rest) {
        shake.rest = { player.getSlope(), player.getCenterProj() };
    }
    shake.elapsedSeconds += deltaSeconds;
    const auto time = shake.elapsedSeconds;
    const auto strength = shake.strength * (1.0 - time / shake.totalSeconds);
    if (strength <= 0.0) {
        player.setSlope(shake.rest->slope);
        player.setCenterProj(shake.rest->centerProj);
        m_shake.reset();
        return;
    }
    const auto slope = 14.0 * strength;
    player.setSlope(shake.rest->slope + static_cast<int>(std::round(
        std::sin(time * 36.0) * slope + std::sin(time * 22.0 + 0.7) * slope * 0.45)));
    player.setCenterProj(shake.rest->centerProj + std::sin(time * 19.0 + 0.3) * 0.06 * strength);
}

const Passage* Lifts::passageFrom(const std::string& layer) const noexcept
{
    const auto passage = std::find_if(m_passages.begin(), m_passages.end(),
        [&layer](const auto& candidate) { return candidate.fromLayer == layer; });
    return passage == m_passages.end() ? nullptr : &*passage;
}

std::optional<LayerTransition> Lifts::cross(const std::string& currentLayer, const Player& player,
    WorldMap& map, double deltaSeconds) const
{
    const auto row = player.getRow(map.getCellDy());
    const auto column = player.getCol(map.getCellDx());
    const auto passage = std::find_if(m_passages.begin(), m_passages.end(), [&](const auto& candidate) {
        return candidate.fromLayer == currentLayer && candidate.contains(row, column);
    });
    if (passage == m_passages.end()) {
        return std::nullopt;
    }
    // Whoever steps back into the doorway finds it open again.
    map.forceDoorClosingAt(passage->entranceRow, passage->entranceColumn, deltaSeconds);
    if (map.doorOpenAmountAt(passage->entranceRow, passage->entranceColumn) > 0.0) {
        return std::nullopt;
    }
    LayerTransition arrival;
    arrival.fromLayer = passage->fromLayer;
    arrival.toLayer = passage->toLayer;
    arrival.targetPlayerStart = samePlace(player, map,
        passage->arrivalRow - passage->row, passage->arrivalColumn - passage->column);
    arrival.hasTargetPlayerStart = true;
    arrival.oneWay = true;
    return arrival;
}

// The carriage of the next level stands at the same place.
std::optional<LayerTransition> Lifts::travel(const std::string& currentLayer, const Player& player,
    const WorldMap& map, double deltaSeconds)
{
    const auto journey = std::find_if(m_journeys.begin(), m_journeys.end(),
        [&currentLayer](const auto& transition) { return transition.fromLayer == currentLayer; });
    if (journey == m_journeys.end()) {
        m_journeySeconds = 0.0;
        return std::nullopt;
    }
    if (m_journeySeconds == 0.0) {
        m_shake = Shake{ .totalSeconds = journey->automaticSeconds, .strength = 0.2 };
    }
    m_journeySeconds += deltaSeconds;
    if (m_journeySeconds < journey->automaticSeconds) {
        return std::nullopt;
    }
    m_journeySeconds = 0.0;
    auto arrival = *journey;
    arrival.targetPlayerStart = samePlace(player, map);
    arrival.hasTargetPlayerStart = true;
    return arrival;
}

void Lifts::measure(const std::string& currentLayer, InstrumentReadings& readings) const
{
    using enum InstrumentReadings::Signal;
    const auto journey = std::find_if(m_journeys.begin(), m_journeys.end(),
        [&currentLayer](const auto& transition) { return transition.fromLayer == currentLayer; });
    readings[Progress] = 1.0;
    readings[Speed] = readings[Distance] = 0.0;
    readings[Power] = 0.1;
    if (journey == m_journeys.end()) {
        return;
    }
    // Speeds up for a third of the way and brakes at the end. The distance is the area below the speed.
    constexpr double departure = 40.0, cruise = 320.0, arrival = 25.0; // Kilometres per hour.
    constexpr double accelerating = 0.35, braking = 0.70;
    const auto total = journey->automaticSeconds;
    const auto moment = std::clamp(m_journeySeconds / total, 0.0, 1.0);
    const auto leg = [&](double from, double to, double before, double after) {
        const auto inside = std::clamp(moment, from, to) - from;
        return inside * (before + 0.5 * (after - before) * inside / (to - from));
    };
    readings[Progress] = moment;
    readings[Speed] = moment < accelerating ? std::lerp(departure, cruise, moment / accelerating)
        : moment < braking ? cruise : std::lerp(cruise, arrival, (moment - braking) / (1.0 - braking));
    readings[Distance] = (leg(0.0, accelerating, departure, cruise) + leg(accelerating, braking, cruise, cruise)
        + leg(braking, 1.0, cruise, arrival)) * total / 3.6;
    readings[Power] = moment < accelerating ? 0.95 : moment < braking ? 0.6 : 0.25;
}

Lifts::Update Lifts::update(const std::string& currentLayer, Player& player, WorldMap& map,
    double deltaSeconds, bool passengersBoarding)
{
    if (auto arrival = travel(currentLayer, player, map, deltaSeconds)) {
        m_shake.reset();
        return { .arrival = std::move(arrival) };
    }
    if (auto arrival = cross(currentLayer, player, map, deltaSeconds)) {
        return { .arrival = std::move(arrival) };
    }
    shakeView(player, deltaSeconds);
    if (m_transitions.empty() || currentLayer.empty()) {
        return {};
    }

    if (m_ride) {
        auto& ride = *m_ride;
        // The wait is bounded in case something blocks the passengers.
        if (passengersBoarding && ride.boardingSeconds < kLongestBoardingSeconds) {
            ride.boardingSeconds += deltaSeconds;
            return {};
        }
        map.forceDoorClosingAt(ride.row, ride.column, deltaSeconds);
        ride.elapsedSeconds += deltaSeconds;
        if (ride.elapsedSeconds < ride.transition.waitSeconds) {
            return {};
        }
        Update update{ .arrival = std::move(ride.transition) };
        m_ride.reset();
        return update;
    }

    const auto row = player.getRow(map.getCellDy());
    const auto column = player.getCol(map.getCellDx());
    if (row < 0 || column < 0 || row >= map.getRowCount() || column >= map.getColCount()) {
        return {};
    }
    const auto blockId = map.blockIdAt(row, column);
    auto available = transitionsAt(currentLayer, row, column, blockId);
    if (available.empty()) {
        m_panel = {};
        m_armed = true;
        return {};
    }
    const auto* block = map.blockAtCell(row, column);
    if (!m_armed || m_panel.visible || (block && block->door.enabled && !map.isDoorOpenAt(row, column))) {
        return {};
    }
    const auto current = std::find(m_layerOrder.begin(), m_layerOrder.end(), currentLayer);
    m_panel = { true, row, column, blockId, std::move(available),
        current == m_layerOrder.end() ? 0 : static_cast<std::size_t>(current - m_layerOrder.begin()) };
    return { .panelOpened = true };
}

void Lifts::arrive(const LayerTransition& transition, WorldMap& map) noexcept
{
    if (transition.hasTargetPlayerStart) {
        map.forceDoorOpenAt(
            static_cast<int>(std::floor(transition.targetPlayerStart.yCell)),
            static_cast<int>(std::floor(transition.targetPlayerStart.xCell)));
    }
    if (m_shake) {
        m_shake->rest.reset();
    }
}
