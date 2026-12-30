// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

// How hard a game is. The player chooses it once, and it stays in the saved game.
enum class Difficulty { Tourist, Recruit, Commander, Veteran, NoWayBack };

struct DifficultyRules {
    const char* code; // In saved games and in the "fromDifficulty" of an enemy.
    const char* name;
    const char* description;
    double enemyDamage; // Of their shots and blows.
    double playerDamage; // To the enemies.
    double ammo; // Rounds that a weapon carries.
};

inline constexpr std::array kDifficulties{
    DifficultyRules{ "tourist", "Tourist", "For the story and the view.", 0.5, 1.25, 1.5 },
    DifficultyRules{ "recruit", "Recruit", "The enemies hit less hard and ammunition lasts longer.", 0.75, 1.1, 1.25 },
    DifficultyRules{ "commander", "Commander", "The mission as it was planned.", 1.0, 1.0, 1.0 },
    DifficultyRules{ "veteran", "Veteran", "More enemies, and better armed.", 1.4, 0.9, 1.0 },
    DifficultyRules{ "no-way-back", "No Way Back", "Too many enemies, too few rounds.", 1.8, 0.8, 0.8 }
};

constexpr const DifficultyRules& rulesOf(Difficulty difficulty) noexcept
{
    return kDifficulties[static_cast<std::size_t>(difficulty)];
}

constexpr std::optional<Difficulty> difficultyFromCode(std::string_view code) noexcept
{
    for (std::size_t index = 0; index < kDifficulties.size(); ++index) {
        if (code == kDifficulties[index].code) {
            return static_cast<Difficulty>(index);
        }
    }
    return std::nullopt;
}
