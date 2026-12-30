// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "GameInfo.h"

#include "JsonFields.h"

#include <fstream>
#include <stdexcept>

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
    const auto path = [&](const char* name) {
        const auto text = readJsonString(document, name, {});
        return text.empty() ? std::filesystem::path()
            : std::filesystem::absolute(file).parent_path() / std::filesystem::path(std::u8string(text.begin(), text.end()));
    };
    GameInfo game{
        .directory = std::filesystem::absolute(file).parent_path(),
        .title = readJsonString(document, "title", {}),
        .subtitle = readJsonString(document, "subtitle", {}),
        .saves = readJsonString(document, "saves", {}),
        .firstWorld = path("firstWorld"),
        .background = path("background")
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
    return game;
}

bool isGameFile(const std::filesystem::path& file)
{
    return file.filename() == "game.json";
}
