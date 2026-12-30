// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Campaign.h"
#include "Checkpoint.h"
#include "Difficulty.h"

#include <filesystem>
#include <optional>
#include <string>

// A game in progress, as it is written to disk. The checkpoints inside do not mention the folder
// of the world, so the game can be moved: use forWorld() before restoring them.
struct SavedGame {
    std::filesystem::path world; // The file to open.
    std::string label; // For the player: the level and the time.
    Difficulty difficulty = Difficulty::Commander;
    double hour = 0.0; // Of the day in the game.
    double missionSeconds = 0.0;
    int livesRemaining = PlayerLife::initialLives;
    double energyPointSeconds = 0.0;
    CampaignProgress campaign; // From the previous worlds of the story.
    GameCheckpoint current; // Where the player goes on.
    GameCheckpoint recovery; // Where the player returns after losing a life.

    // Takes the names of the sprites out of, or into, a world file.
    static GameCheckpoint withoutWorld(GameCheckpoint checkpoint, const std::string& worldPath);
    static GameCheckpoint forWorld(GameCheckpoint checkpoint, const std::string& worldPath);

    // The world file. Looks in the given folder when it is no longer where it was, and throws when it is not there either.
    std::filesystem::path findWorld(const std::filesystem::path& otherDirectory) const;
};

std::string savedGameLabel(const std::string& levelName); // With the date and time of now.

// Both throw std::runtime_error with a message for the player. A failed write keeps the previous file.
void writeSavedGame(const std::filesystem::path& file, const SavedGame& game);
std::optional<SavedGame> readSavedGame(const std::filesystem::path& file); // Empty when there is no file.
