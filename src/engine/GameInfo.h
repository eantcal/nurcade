// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A finished game made with the engine, from its game.json. With one, the player opens on a title screen and
// hides the tools of the developer. Without one it plays single worlds.
struct GameInfo {
    struct Spot { // On the map, as shares of the picture.
        double x = 0.0;
        double y = 0.0;
    };
    // A mission on the map between the missions.
    struct Place {
        std::string name;
        std::string world; // The name of its file.
        Spot at;
        std::vector<Spot> route; // Where the line from the mission before bends.
        std::optional<Spot> label; // The middle of its name. Above the place when missing.
    };

    std::filesystem::path directory; // Of the game. Its texts are in languages/, like those of a world.
    std::string title;
    std::string subtitle; // Shown above the menu, in the language of the player. May be empty.
    std::string saves; // Name of its folder for saved games and settings.
    std::filesystem::path firstWorld; // Where a new game starts.
    std::filesystem::path background; // A picture for the title screen that already carries the title. May be empty.
    std::filesystem::path logo; // Takes the place of the title in letters when there is no background. May be empty.
    // TrueType files for the texts on the screen. Those of the system take the place of a missing one.
    std::filesystem::path textFont;
    std::filesystem::path tableFont; // Fixed pitch, for columns of numbers.
    std::filesystem::path titleFont;
    std::filesystem::path map; // The picture of the map. May be empty.
    std::filesystem::path mapShot; // The sound of the shot that strikes a finished mission. May be empty.
    std::vector<Place> places; // In the order of the story. Without them there is no map.
};

void useFonts(const GameInfo& game); // For the texts of the HUD.

// Files are relative to game.json. Throws std::runtime_error with a message for the author.
GameInfo readGameInfo(const std::filesystem::path& file);

bool isGameFile(const std::filesystem::path& file); // By its name.
