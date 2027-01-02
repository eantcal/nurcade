// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SavedGame.h"

#include <nlohmann/json.hpp>

#include <ctime>
#include <fstream>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PlayerCombatStats, maxHealth, health)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PlayerKit,
    keys, mapUnlocked, mapShowsActors, mapShowsSupplies, flashlight, flashlightOn, flashlightCharge)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RuntimeActorState,
    x, y, facingRadians, health, dead, visible, deathAnimationStarted)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SpriteLedger,
    consumed, exploded, propHealth, actors, visitedLayers, openPortals, brokenGlass, crushed, captiveFreed)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Arsenal::State::Entry, file, unlocked, ammoInMagazine, reserveAmmo)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Arsenal::State, entries, activeFile)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CampaignProgress, score, seconds, weapons, flashlight, flashlightOn, flashlightCharge)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GameCheckpoint,
    valid, layerId, playerX, playerY, playerAlpha, playerSlope, playerCenterProj, combatStats, kit, ledger, weapons)

namespace {

constexpr int kVersion = 1;

std::string utf8(const std::filesystem::path& path)
{
    const auto text = path.generic_u8string();
    return { text.begin(), text.end() };
}

std::filesystem::path pathFromUtf8(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

template<class Rename>
void renameSprites(SpriteLedger& ledger, const Rename& rename)
{
    const auto inMap = [&rename](auto& states) {
        std::remove_reference_t<decltype(states)> renamed;
        for (auto& [key, state] : states) {
            renamed.emplace(rename(key), std::move(state));
        }
        states = std::move(renamed);
    };
    inMap(ledger.consumed);
    inMap(ledger.exploded);
    inMap(ledger.propHealth);
    inMap(ledger.actors);
    std::set<std::string> portals;
    for (const auto& key : ledger.openPortals) {
        portals.insert(rename(key));
    }
    ledger.openPortals = std::move(portals);
}

} // namespace

GameCheckpoint SavedGame::withoutWorld(GameCheckpoint checkpoint, const std::string& worldPath)
{
    renameSprites(checkpoint.ledger, [&worldPath](const std::string& key) {
        return key.starts_with(worldPath) ? key.substr(worldPath.size()) : key;
    });
    return checkpoint;
}

GameCheckpoint SavedGame::forWorld(GameCheckpoint checkpoint, const std::string& worldPath)
{
    renameSprites(checkpoint.ledger, [&worldPath](const std::string& key) {
        return key.starts_with('|') ? worldPath + key : key;
    });
    return checkpoint;
}

std::filesystem::path SavedGame::findWorld(const std::filesystem::path& otherDirectory) const
{
    std::error_code error;
    for (const auto& file : { world, otherDirectory / world.filename() }) {
        if (std::filesystem::is_regular_file(file, error)) {
            return file;
        }
    }
    throw std::runtime_error("The world of the saved game is missing: " + utf8(world));
}

std::string savedGameLabel(const std::string& levelName)
{
    const auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32] = {};
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
    return levelName + ", " + text;
}

void writeSavedGame(const std::filesystem::path& file, const SavedGame& game)
{
    const nlohmann::json document{
        { "version", kVersion },
        { "world", utf8(game.world) },
        { "label", game.label },
        { "difficulty", rulesOf(game.difficulty).code },
        { "hour", game.hour },
        { "missionSeconds", game.missionSeconds },
        { "livesRemaining", game.livesRemaining },
        { "energyPointSeconds", game.energyPointSeconds },
        { "campaign", game.campaign },
        { "current", game.current },
        { "recovery", game.recovery }
    };
    const auto text = document.dump(1, '\t', false, nlohmann::json::error_handler_t::replace);

    auto draft = file;
    draft += ".new";
    std::error_code error;
    {
        std::ofstream output(draft, std::ios::binary);
        output << text;
        output.close();
        if (!output) {
            std::filesystem::remove(draft, error);
            throw std::runtime_error("The game could not be saved.");
        }
    }
    std::filesystem::rename(draft, file, error);
    if (error) {
        throw std::runtime_error("The game could not be saved: " + error.message());
    }
}

std::optional<SavedGame> readSavedGame(const std::filesystem::path& file)
{
    std::error_code error;
    if (!std::filesystem::exists(file, error)) {
        return std::nullopt;
    }
    try {
        std::ifstream input(file, std::ios::binary);
        const auto document = nlohmann::json::parse(input);
        if (document.at("version").get<int>() != kVersion) {
            throw std::runtime_error("The saved game comes from another version of the player.");
        }
        SavedGame game;
        game.world = pathFromUtf8(document.at("world").get<std::string>());
        game.label = document.value("label", std::string());
        game.difficulty = difficultyFromCode(document.value("difficulty", std::string())).value_or(Difficulty::Commander);
        game.hour = document.at("hour").get<double>();
        game.missionSeconds = document.at("missionSeconds").get<double>();
        game.livesRemaining = document.at("livesRemaining").get<int>();
        game.energyPointSeconds = document.at("energyPointSeconds").get<double>();
        game.campaign = document.at("campaign").get<CampaignProgress>();
        game.current = document.at("current").get<GameCheckpoint>();
        game.recovery = document.at("recovery").get<GameCheckpoint>();
        return game;
    }
    catch (const nlohmann::json::exception&) {
        throw std::runtime_error("The saved game cannot be read.");
    }
}
