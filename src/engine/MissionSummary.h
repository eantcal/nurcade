// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"
#include "Mission.h"

#include <string>
#include <vector>

// Where a world stands in a longer story.
struct MissionChapter {
    std::string title = "MISSION COMPLETE";
    std::string next; // What Enter does after the count, or empty in the last world.
    int previousScore = 0;
    double previousSeconds = 0.0;
};

// The score after the goal: counters that run up, the best five and the player's name.
class MissionSummary {
public:
    struct Entry {
        std::string name;
        int score = 0;
        double seconds = 0.0;
    };

    // The best scores are kept in a JSON file. Only the last world adds to them.
    void begin(const GameCompletionStats& stats, double seconds, std::string leaderboardFile, MissionChapter chapter = {});

    // Returns true when a counter should tick.
    bool advance(double seconds);

    bool enteringName() const noexcept { return m_stage == Stage::Name; }
    bool awaitingRestart() const noexcept { return m_stage == Stage::Done; }
    bool awaitingNextWorld() const noexcept { return m_stage == Stage::Next; }
    int totalScore() const noexcept { return m_totalScore; } // With the previous worlds.
    double totalSeconds() const noexcept { return m_chapter.previousSeconds + m_seconds; }
    const std::vector<Entry>& leaderboard() const noexcept { return m_leaderboard; }

    // These work only while the name is being entered.
    void type(char character); // Ignores everything but printable ASCII.
    void erase();
    void submitName(); // "PLAYER" when empty.
    void skipName();

    void draw(HudCanvas& canvas, const HudRect& viewport) const;

private:
    enum class Stage { Enemies, Items, Props, Score, Name, Done, Next };

    bool counting() const noexcept { return m_stage < Stage::Name; }
    bool qualifies() const noexcept;

    Stage m_stage = Stage::Enemies;
    GameCompletionStats m_stats;
    MissionChapter m_chapter;
    double m_seconds = 0.0;
    int m_timeBonus = 0;
    int m_totalScore = 0;
    // As displayed.
    int m_enemies = 0;
    int m_items = 0;
    int m_destroyedProps = 0;
    int m_score = 0;

    double m_tickCooldown = 0.0;
    std::string m_name;
    std::string m_file;
    std::vector<Entry> m_leaderboard;
};
