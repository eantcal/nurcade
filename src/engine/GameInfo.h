// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <filesystem>
#include <string>

// A finished game made with the engine, from its game.json. With one, the player opens on a title screen and
// hides the tools of the developer. Without one it plays single worlds.
struct GameInfo {
    std::filesystem::path directory; // Of the game. Its texts are in languages/, like those of a world.
    std::string title;
    std::string subtitle; // Shown above the menu, in the language of the player. May be empty.
    std::string saves; // Name of its folder for saved games and settings.
    std::filesystem::path firstWorld; // Where a new game starts.
    std::filesystem::path background; // A picture for the title screen that already carries the title. May be empty.
};

// Files are relative to game.json. Throws std::runtime_error with a message for the author.
GameInfo readGameInfo(const std::filesystem::path& file);

bool isGameFile(const std::filesystem::path& file); // By its name.
