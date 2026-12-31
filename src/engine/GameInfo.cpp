// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "GameInfo.h"

#include "HudCanvas.h"
#include "JsonFields.h"

#include <fstream>
#include <stdexcept>

namespace {

// Throws std::invalid_argument.
GameInfo::Spot readSpot(const nlohmann::json& node)
{
    if (!node.is_array() || node.size() != 2 || !node[0].is_number() || !node[1].is_number()) {
        throw std::invalid_argument("a point of the map must have two numbers.");
    }
    const GameInfo::Spot spot{ node[0].get<double>(), node[1].get<double>() };
    if (spot.x < 0.0 || spot.x > 1.0 || spot.y < 0.0 || spot.y > 1.0) {
        throw std::invalid_argument("the points of the map go from 0 to 1.");
    }
    return spot;
}

std::vector<GameInfo::Place> readPlaces(const nlohmann::json& map)
{
    const auto list = map.find("places");
    if (list == map.end() || !list->is_array() || list->empty()) {
        throw std::invalid_argument("\"map\" has no places.");
    }
    std::vector<GameInfo::Place> places;
    for (const auto& node : *list) {
        GameInfo::Place place{ readJsonString(node, "name", {}), readJsonString(node, "world", {}) };
        if (place.name.empty() || place.world.empty() || !node.contains("at")) {
            throw std::invalid_argument("every place of the map needs \"name\", \"world\" and \"at\".");
        }
        place.at = readSpot(node["at"]);
        for (const auto& bend : node.value("route", nlohmann::json::array())) {
            place.route.push_back(readSpot(bend));
        }
        if (node.contains("label")) {
            place.label = readSpot(node["label"]);
        }
        places.push_back(std::move(place));
    }
    return places;
}

} // namespace

void useFonts(const GameInfo& game)
{
    hudFontFiles() = { game.textFont, game.textFont, game.tableFont.empty() ? game.textFont : game.tableFont, game.titleFont };
}

GameInfo readGameInfo(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    const auto document = nlohmann::json::parse(input, nullptr, false);
    const auto fail = [&file](const std::string& reason) {
        throw std::runtime_error(file.string() + ": " + reason);
    };
    if (!document.is_object()) {
        fail("this is not a readable game file.");
    }
    const auto pathIn = [&](const nlohmann::json& node, const char* name) {
        const auto text = readJsonString(node, name, {});
        return text.empty() ? std::filesystem::path()
            : std::filesystem::absolute(file).parent_path() / std::filesystem::path(std::u8string(text.begin(), text.end()));
    };
    const auto path = [&](const char* name) { return pathIn(document, name); };
    GameInfo game{
        .directory = std::filesystem::absolute(file).parent_path(),
        .title = readJsonString(document, "title", {}),
        .subtitle = readJsonString(document, "subtitle", {}),
        .saves = readJsonString(document, "saves", {}),
        .firstWorld = path("firstWorld"),
        .background = path("background"),
        .logo = path("logo")
    };
    if (game.title.empty()) {
        fail("\"title\" is missing.");
    }
    // It becomes the name of a folder.
    if (game.saves.empty() || game.saves.front() == '.' || game.saves.find_first_of("/\\:*?\"<>|") != std::string::npos) {
        fail("\"saves\" must be the name of a folder.");
    }
    if (std::error_code error; !std::filesystem::is_regular_file(game.firstWorld, error)) {
        fail("\"firstWorld\" is not a file.");
    }
    if (const auto fonts = document.find("fonts"); fonts != document.end() && fonts->is_object()) {
        for (const auto& [name, target] : { std::pair{ "text", &game.textFont }, { "table", &game.tableFont }, { "title", &game.titleFont } }) {
            *target = pathIn(*fonts, name);
            if (std::error_code error; !target->empty() && !std::filesystem::is_regular_file(*target, error)) {
                fail(std::string("the font \"") + name + "\" is not a file.");
            }
        }
    }
    if (const auto map = document.find("map"); map != document.end()) {
        try {
            game.map = pathIn(*map, "picture");
            game.mapShot = pathIn(*map, "shot");
            game.places = readPlaces(*map);
        }
        catch (const std::exception& error) {
            fail(error.what());
        }
    }
    return game;
}

bool isGameFile(const std::filesystem::path& file)
{
    return file.filename() == "game.json";
}
