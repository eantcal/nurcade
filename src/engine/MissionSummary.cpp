// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "MissionSummary.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <fstream>
#include <utility>

namespace {

constexpr std::size_t kLeaderboardSize = 5;
constexpr std::size_t kLongestName = 16;
constexpr int kMissionPoints = 5000;
constexpr int kEnemyPoints = 500;
constexpr int kItemPoints = 100;
constexpr int kPropPenalty = 150;
constexpr int kNodePoints = 250;
constexpr int kRescuePoints = 2000;
constexpr int kSectorPoints = 200;
constexpr int kParSeconds = 1800;
constexpr int kPointsPerSecond = 5;

bool better(const MissionSummary::Entry& left, const MissionSummary::Entry& right) noexcept
{
    return left.score != right.score ? left.score > right.score : left.seconds < right.seconds;
}

void keepBest(std::vector<MissionSummary::Entry>& entries)
{
    std::sort(entries.begin(), entries.end(), better);
    if (entries.size() > kLeaderboardSize) {
        entries.resize(kLeaderboardSize);
    }
}

// A missing or damaged file gives an empty list.
std::vector<MissionSummary::Entry> readLeaderboard(const std::string& file)
{
    std::vector<MissionSummary::Entry> entries;
    std::ifstream input(file);
    const auto document = nlohmann::json::parse(input, nullptr, false);
    if (!document.is_array()) {
        return entries;
    }
    try {
        for (const auto& item : document) {
            if (item.is_object()) {
                entries.push_back({ item.value("name", std::string("PLAYER")),
                    item.value("score", 0), item.value("completionSeconds", 0.0) });
            }
        }
    }
    catch (const std::exception&) {
        entries.clear();
    }
    keepBest(entries);
    return entries;
}

void writeLeaderboard(const std::string& file, const std::vector<MissionSummary::Entry>& entries)
{
    auto document = nlohmann::json::array();
    for (const auto& entry : entries) {
        document.push_back({ { "name", entry.name }, { "score", entry.score }, { "completionSeconds", entry.seconds } });
    }
    std::ofstream(file, std::ios::trunc) << document.dump(2);
}

std::string formatTime(double seconds)
{
    const auto total = std::max(0, static_cast<int>(std::round(seconds)));
    char text[32]{};
    std::snprintf(text, sizeof(text), "%02d:%02d", total / 60, total % 60);
    return text;
}

bool countUp(int& displayed, int target)
{
    if (displayed >= target) {
        return false;
    }
    displayed = std::min(target, displayed + std::max(1, target / 24));
    return true;
}

} // namespace

void MissionSummary::begin(const GameCompletionStats& stats, double seconds, std::string leaderboardFile,
    MissionChapter chapter)
{
    *this = {};
    m_stats = stats;
    m_seconds = seconds;
    m_timeBonus = std::max(0, kParSeconds - static_cast<int>(std::floor(seconds))) * kPointsPerSecond;
    // Only worlds with nodes or a captive ask to be explored.
    const auto exploration = (stats.totalNodes > 0 ? stats.destroyedNodes * kNodePoints : 0)
        + (stats.totalNodes > 0 || stats.totalCaptives > 0 ? stats.exploredSectors * kSectorPoints : 0)
        + stats.freedCaptives * kRescuePoints;
    m_totalScore = chapter.previousScore + std::max(0, kMissionPoints + stats.killedEnemies * kEnemyPoints
        + stats.acquiredItems * kItemPoints + exploration + m_timeBonus - stats.destroyedProps * kPropPenalty);
    m_chapter = std::move(chapter);
    m_file = std::move(leaderboardFile);
    m_leaderboard = readLeaderboard(m_file);
}

bool MissionSummary::qualifies() const noexcept
{
    return m_leaderboard.size() < kLeaderboardSize || better({ {}, m_totalScore, totalSeconds() }, m_leaderboard.back());
}

bool MissionSummary::advance(double seconds)
{
    if (!counting() || seconds <= 0.0) {
        return false;
    }
    m_tickCooldown = std::max(0.0, m_tickCooldown - seconds);
    bool changed = false;
    switch (m_stage) {
    case Stage::Enemies:
        changed = countUp(m_enemies, m_stats.killedEnemies);
        break;
    case Stage::Items:
        changed = countUp(m_items, m_stats.acquiredItems);
        break;
    case Stage::Props:
        changed = countUp(m_destroyedProps, m_stats.destroyedProps);
        break;
    default:
        changed = countUp(m_score, m_totalScore);
        break;
    }
    if (!changed) {
        m_stage = m_stage != Stage::Score ? static_cast<Stage>(static_cast<int>(m_stage) + 1)
            : !m_chapter.next.empty() ? Stage::Next
            : qualifies() ? Stage::Name : Stage::Done;
        return false;
    }
    if (m_tickCooldown > 0.0) {
        return false;
    }
    m_tickCooldown = 0.075;
    return true;
}

void MissionSummary::type(char character)
{
    if (enteringName() && character >= ' ' && character <= '~' && m_name.size() < kLongestName) {
        m_name.push_back(character);
    }
}

void MissionSummary::erase()
{
    if (enteringName() && !m_name.empty()) {
        m_name.pop_back();
    }
}

void MissionSummary::submitName()
{
    if (!enteringName()) {
        return;
    }
    if (m_name.empty()) {
        m_name = "PLAYER";
    }
    m_leaderboard.push_back({ m_name, m_totalScore, totalSeconds() });
    keepBest(m_leaderboard);
    writeLeaderboard(m_file, m_leaderboard);
    m_stage = Stage::Done;
}

void MissionSummary::skipName()
{
    if (enteringName()) {
        m_name.clear();
        submitName();
    }
}

void MissionSummary::draw(HudCanvas& canvas, const HudRect& viewport) const
{
    if (viewport.width() < 360 || viewport.height() < 360) {
        return;
    }
    const auto width = std::min(680, viewport.width() - 40);
    const bool nodes = m_stats.totalNodes > 0;
    const bool rescue = m_stats.totalCaptives > 0;
    const bool last = m_chapter.next.empty();
    const auto wanted = (counting() ? 430 : last ? 650 : 360) + (nodes || rescue ? 28 : 0) + (nodes ? 28 : 0) + (rescue ? 28 : 0) + (m_chapter.previousScore > 0 ? 28 : 0);
    const auto height = std::min(wanted, viewport.height() - 30);
    const auto left = viewport.left + (viewport.width() - width) / 2;
    const auto top = viewport.top + (viewport.height() - height) / 2;
    const HudRect panel{ left, top, left + width, top + height };
    canvas.fill(panel, hudRgb(12, 16, 22));
    canvas.frame(panel, { hudRgb(205, 162, 58), 2 });
    const auto& title = m_chapter.title;
    canvas.text(left + (width - canvas.textWidth(title, HudFont::Title)) / 2, top + 18,
        title, hudRgb(255, 220, 88), HudFont::Title);

    auto y = top + 68;
    const auto line = [&](const std::string& text, HudColor color = hudRgb(225, 230, 235)) {
        canvas.text(left + 34, y, text, color, HudFont::Table);
        y += 28;
    };
    // Labels on the left, then the counts and the points, each against its own right edge.
    const auto row = [&](const std::string& label, const std::string& value, const std::string& points, HudColor color = hudRgb(225, 230, 235)) {
        const auto against = [&](int right, const std::string& text) {
            canvas.text(right - canvas.textWidth(text, HudFont::Table), y, text, color, HudFont::Table);
        };
        against(left + width * 2 / 3, value);
        against(left + width - 34, points);
        line(label, color);
    };
    const auto count = [](int done, int total) { return std::to_string(done) + "/" + std::to_string(total); };
    const auto plus = [](int points) { return "+" + std::to_string(points); };
    row("TIME", formatTime(m_seconds), {});
    row("ENEMIES DEFEATED", count(m_enemies, m_stats.totalEnemies), plus(m_enemies * kEnemyPoints));
    if (nodes) {
        row("ALIEN NODES", count(m_stats.destroyedNodes, m_stats.totalNodes), plus(m_stats.destroyedNodes * kNodePoints));
    }
    if (rescue) {
        row("PRISONERS RESCUED", count(m_stats.freedCaptives, m_stats.totalCaptives), plus(m_stats.freedCaptives * kRescuePoints));
    }
    if (nodes || rescue) {
        row("SECTORS EXPLORED", count(m_stats.exploredSectors, m_stats.totalSectors), plus(m_stats.exploredSectors * kSectorPoints));
    }
    row("ITEMS", count(m_items, m_stats.totalItems), plus(m_items * kItemPoints));
    row("PROPERTY DESTROYED", count(m_destroyedProps, m_stats.totalDestructibleProps),
        "-" + std::to_string(m_destroyedProps * kPropPenalty), hudRgb(240, 155, 130));
    row("TIME BONUS", {}, plus(m_timeBonus));
    row("MISSION BONUS", {}, plus(kMissionPoints));
    if (m_chapter.previousScore > 0) {
        row("PREVIOUS BUILDING", {}, plus(m_chapter.previousScore));
    }
    row("TOTAL SCORE", {}, std::to_string(m_score), hudRgb(255, 220, 88));
    if (counting()) {
        return;
    }

    y += 8;
    if (!last) {
        line("ENTER: " + m_chapter.next, hudRgb(150, 230, 150));
        return;
    }
    line("TOP FIVE", hudRgb(140, 205, 255));
    if (m_leaderboard.empty()) {
        line("No completed missions recorded", hudRgb(140, 148, 160));
    }
    for (std::size_t index = 0; index < m_leaderboard.size(); ++index) {
        const auto& entry = m_leaderboard[index];
        row(std::to_string(index + 1) + ". " + entry.name, formatTime(entry.seconds), std::to_string(entry.score));
    }
    if (enteringName()) {
        line("TOP FIVE - ENTER NAME: " + m_name + "_", hudRgb(150, 230, 150));
        line("ENTER: SAVE   ESC: USE PLAYER", hudRgb(150, 158, 170));
    }
    else {
        line("START A NEW MISSION?   Y: YES   N: NO", hudRgb(150, 230, 150));
    }
}
