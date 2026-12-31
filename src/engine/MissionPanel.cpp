// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "MissionPanel.h"

#include <algorithm>
#include <vector>

namespace {

constexpr int kMargin = 24;
constexpr int kLineHeight = 24;
constexpr auto kBackground = hudRgb(12, 18, 24);
constexpr auto kBorder = hudRgb(70, 170, 190);
constexpr auto kTitle = hudRgb(120, 225, 240);
constexpr auto kText = hudRgb(225, 232, 238);
constexpr auto kHint = hudRgb(150, 160, 172);

HudRect openPanel(HudCanvas& canvas, const HudRect& viewport, int width, int height, const std::string& title)
{
    width = std::min(width, viewport.width() - 32);
    height = std::min(height, viewport.height() - 24);
    const auto left = viewport.left + (viewport.width() - width) / 2;
    const auto top = viewport.top + (viewport.height() - height) / 2;
    const HudRect panel{ left, top, left + width, top + height };
    canvas.fill(panel, kBackground);
    canvas.frame(panel, { kBorder, 2 });
    canvas.text(left + kMargin, top + 16, title, kTitle, HudFont::Large);
    return panel;
}

} // namespace

std::vector<std::string> wrapText(HudCanvas& canvas, const std::string& text, int width, HudFont font)
{
    const auto paragraph = translated(text);
    std::vector<std::string> lines;
    std::string line;
    std::size_t start = 0;
    while (start <= paragraph.size()) {
        const auto end = std::min(paragraph.find(' ', start), paragraph.size());
        const auto word = paragraph.substr(start, end - start);
        const auto longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && canvas.textWidth(longer, font) > width) {
            lines.push_back(line);
            line = word;
        }
        else {
            line = longer;
        }
        start = end + 1;
    }
    lines.push_back(line);
    return lines;
}

void drawBriefing(HudCanvas& canvas, const HudRect& viewport, const MissionPlan& plan)
{
    if (viewport.width() < 240 || viewport.height() < 180) {
        return;
    }
    const auto width = std::min(720, viewport.width() - 32);
    std::vector<std::string> lines;
    for (const auto& paragraph : plan.briefing) {
        const auto wrapped = wrapText(canvas, paragraph, width - 2 * kMargin, HudFont::Small);
        lines.insert(lines.end(), wrapped.begin(), wrapped.end());
    }
    const auto panel = openPanel(canvas, viewport, width,
        104 + static_cast<int>(lines.size()) * kLineHeight, "MISSION: " + plan.title);
    canvas.beginClip({ panel.left, panel.top, panel.right, panel.bottom - 40 });
    auto y = panel.top + 54;
    for (const auto& line : lines) {
        canvas.text(panel.left + kMargin, y, line, kText, HudFont::Small);
        y += kLineHeight;
    }
    canvas.endClip();
    canvas.text(panel.left + kMargin, panel.bottom - 32, "Enter: begin   Tab: mission status during the game",
        kHint, HudFont::Small);
}

void drawSubtitle(HudCanvas& canvas, const HudRect& viewport, const std::string& speaker, const std::string& text)
{
    constexpr int kHintHeight = 52; // Kept free for the hint below.
    const auto lines = wrapText(canvas, speaker.empty() ? text : speaker + ": " + text,
        std::min(900, viewport.width() - 4 * kMargin), HudFont::Large);
    auto width = 0;
    for (const auto& line : lines) {
        width = std::max(width, canvas.textWidth(line, HudFont::Large));
    }
    constexpr int lineHeight = kLineHeight + 4;
    const auto middle = (viewport.left + viewport.right) / 2;
    const auto bottom = viewport.bottom - kHintHeight;
    auto y = bottom - 12 - lineHeight * static_cast<int>(lines.size());
    canvas.fill({ middle - width / 2 - kMargin, y - 8, middle + width / 2 + kMargin, bottom }, kBackground);
    for (const auto& line : lines) {
        canvas.text(middle - canvas.textWidth(line, HudFont::Large) / 2, y, line, kText, HudFont::Large);
        y += lineHeight;
    }
}

std::string spokenBriefing(const MissionPlan& plan)
{
    std::string text;
    for (const auto& line : plan.briefing) {
        if (!line.empty()) {
            text += (text.empty() ? "" : "\n") + (line.starts_with("- ") ? line.substr(2) : line);
        }
    }
    return text;
}

void drawMissionStatus(HudCanvas& canvas, const HudRect& viewport, const MissionPlan& plan,
    const GameCompletionStats& stats)
{
    if (viewport.width() < 240 || viewport.height() < 260) {
        return;
    }
    const auto panel = openPanel(canvas, viewport, 480, 244 + 28 * stats.totalCaptives, "MISSION STATUS");
    auto y = panel.top + 54;
    const auto line = [&](const std::string& label, const std::string& value, HudColor color) {
        canvas.text(panel.left + kMargin, y, label, kText, HudFont::Small);
        canvas.text(panel.right - kMargin - canvas.textWidth(value, HudFont::Small), y, value, color, HudFont::Small);
        y += kLineHeight + 4;
    };
    const auto count = [&line](const std::string& label, int done, int total) {
        line(label, std::to_string(done) + "/" + std::to_string(total),
            total > 0 && done >= total ? hudRgb(150, 230, 150) : hudRgb(255, 220, 88));
    };
    const auto good = hudRgb(150, 230, 150);
    const auto bad = hudRgb(240, 120, 110);
    if (stats.totalNodes > 0) {
        count("Alien nodes destroyed", stats.destroyedNodes, stats.totalNodes);
    }
    if (stats.totalCaptives > 0) {
        count("Keys found", stats.collectedKeys, stats.totalKeys);
        const bool freed = stats.freedCaptives >= stats.totalCaptives;
        line(plan.captiveName, freed ? "RESCUED" : "HELD PRISONER", freed ? good : bad);
    }
    count("Sectors explored", stats.exploredSectors, stats.totalSectors);
    count("Hostiles eliminated", stats.killedEnemies, stats.totalEnemies);
    count("Items recovered", stats.acquiredItems, stats.totalItems);
    const bool open = stats.goalOpen();
    line(plan.exitName.empty() ? "Exit" : plan.exitName, open ? "AVAILABLE" : "UNAVAILABLE",
        open ? good : bad);
    canvas.text(panel.left + kMargin, panel.bottom - 30, "Tab: close", kHint, HudFont::Small);
}

std::string missionProgress(const GameCompletionStats& stats)
{
    if (stats.totalNodes == 0 && stats.totalCaptives == 0) {
        return "SECTORS " + std::to_string(stats.exploredSectors) + "/" + std::to_string(stats.totalSectors);
    }
    if (stats.totalNodes > 0) {
        return "NODES " + std::to_string(stats.destroyedNodes) + "/" + std::to_string(stats.totalNodes);
    }
    return stats.freedCaptives >= stats.totalCaptives ? "RESCUED"
        : "KEYS " + std::to_string(stats.collectedKeys) + "/" + std::to_string(stats.totalKeys);
}

std::string lockedGoalMessage(const MissionPlan& plan, const GameCompletionStats& stats)
{
    const auto remaining = stats.remainingNodes();
    if (remaining <= 0 && !stats.neededRecording.empty()) {
        return (plan.exitName.empty() ? "Exit" : plan.exitName) + " locked. " + stats.neededRecording;
    }
    if (remaining <= 0) {
        return (plan.exitName.empty() ? "Exit" : plan.exitName) + " locked: we cannot leave without " + plan.captiveName;
    }
    return (plan.exitName.empty() ? "Exit" : plan.exitName) + " locked: " + std::to_string(remaining)
        + (remaining == 1 ? " alien node left" : " alien nodes left");
}
