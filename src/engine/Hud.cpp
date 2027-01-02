// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Hud.h"

#include "Arsenal.h"
#include "Combat.h"
#include "Lifts.h"
#include "Pickups.h"
#include "Player.h"
#include "PlayerLife.h"
#include "SpriteCollection.h"
#include "TextCompare.h"
#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>

namespace {

constexpr HudColor kLabelColor = hudRgb(245, 245, 245);
constexpr HudColor kAccentColor = hudRgb(255, 220, 88);
constexpr HudColor kGuideColor = hudRgb(119, 231, 248);
constexpr HudColor kAlarmColor = hudRgb(255, 170, 70);
constexpr HudColor kSlotColor = hudRgb(18, 21, 26);
constexpr HudColor kPanelColor = hudRgb(18, 22, 30);
constexpr std::uint64_t kMessageMs = 4000;
constexpr std::uint64_t kCharacterMs = 60; // A long message stays until it can be read.
constexpr std::size_t kLoggedEvents = 8;

HudRect centered(const HudRect& viewport, int width, int height)
{
    return {
        viewport.left + (viewport.width() - width) / 2,
        viewport.top + (viewport.height() - height) / 2,
        viewport.left + (viewport.width() + width) / 2,
        viewport.top + (viewport.height() + height) / 2
    };
}

std::string wholeNumber(double value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", value);
    return text;
}

HudRect fitInside(const Texture& image, const HudRect& bounds)
{
    if (image.empty() || bounds.width() <= 0 || bounds.height() <= 0) {
        return bounds;
    }
    const auto scale = std::min(
        static_cast<double>(bounds.width()) / image.width(),
        static_cast<double>(bounds.height()) / image.height());
    const auto width = std::max(1, static_cast<int>(std::round(image.width() * scale)));
    const auto height = std::max(1, static_cast<int>(std::round(image.height() * scale)));
    const auto left = bounds.left + (bounds.width() - width) / 2;
    const auto top = bounds.top + (bounds.height() - height) / 2;
    return { left, top, left + width, top + height };
}

void drawDrawnKey(HudCanvas& canvas, const HudRect& slot, HudColor color)
{
    const auto centerY = slot.top + slot.height() / 2;
    const auto ring = std::min(10, slot.height() / 3);
    const HudPen pen{ hudRgb(20, 20, 18), 2 };
    const auto ringRight = slot.left + 7 + ring;
    canvas.ellipse({ slot.left + 7, centerY - ring / 2, ringRight, centerY + ring / 2 }, color, pen);
    canvas.line({ { ringRight, centerY }, { slot.right - 8, centerY }, { slot.right - 8, centerY + 6 } }, pen);
    canvas.line({ { slot.right - 13, centerY }, { slot.right - 13, centerY + 5 } }, pen);
}

HudColor cellColor(const WorldMap& map, int row, int column)
{
    const auto cell = map[static_cast<std::uint32_t>(row)][static_cast<std::uint32_t>(column)];
    const auto* block = map.blockAtCell(row, column);
    const bool blocks = block ? block->hasAnyCollidingSpan || block->hasAnySolidSpan : MapCell::hasSolidWall(cell);
    const bool transparent = block ? block->hasAnyTransparentSpan : MapCell::hasTransparentWall(cell);
    return blocks ? hudRgb(64, 64, 64) : transparent ? hudRgb(155, 180, 188) : hudRgb(178, 188, 172);
}

void drawDoorMarker(HudCanvas& canvas, const HudRect& cell, double openAmount, const std::string& requiredKey)
{
    const auto size = std::min(cell.width(), cell.height());
    if (size < 3) {
        return;
    }
    const auto inset = size >= 6 ? 1 : 0;
    canvas.fill({ cell.left + inset, cell.top + inset, cell.right - inset, cell.bottom - inset },
        !requiredKey.empty() ? keyColor(requiredKey)
            : openAmount >= 0.75 ? hudRgb(80, 212, 150)
            : openAmount > 0.02 ? hudRgb(245, 190, 70)
            : hudRgb(236, 112, 54));
    if (requiredKey.empty() || size < 8) {
        return;
    }
    const auto x = (cell.left + cell.right) / 2;
    const auto y = (cell.top + cell.bottom) / 2;
    const auto radius = std::max(2, size / 6);
    const HudPen pen{ hudRgb(24, 24, 20), std::max(1, size / 9) };
    canvas.ellipse({ x - radius - 2, y - radius, x + radius - 1, y + radius + 1 }, std::nullopt, pen);
    canvas.line({ { x + radius - 1, y }, { x + radius + 4, y }, { x + radius + 4, y + 3 } }, pen);
}

void drawLiftMarker(HudCanvas& canvas, const HudRect& cell)
{
    const auto size = std::min(cell.width(), cell.height());
    if (size < 5) {
        return;
    }
    const auto radius = std::max(2, size / 3);
    const auto x = (cell.left + cell.right) / 2;
    const auto y = (cell.top + cell.bottom) / 2;
    canvas.ellipse({ x - radius, y - radius, x + radius + 1, y + radius + 1 },
        hudRgb(120, 86, 214), { hudRgb(245, 225, 120) });
    if (size >= 13) {
        canvas.text(x - 4, y - 7, "L", hudRgb(255, 245, 180), HudFont::Small);
    }
}

// A cross for first aid, a triangle for weapons and a diamond for keys.
void drawSupply(HudCanvas& canvas, const Combat& combat, const RuntimeSpriteInfo& info, HudPoint at, bool showSupplies)
{
    const bool health = showSupplies && isMedikitPickup(info);
    const bool weapon = showSupplies && combat.offersWeapon(info);
    if (!health && !weapon && !isKeyPickup(info)) {
        return;
    }
    const auto [x, y] = at;
    const HudPen pen{ hudRgb(25, 25, 20) };
    if (health) {
        canvas.polygon({
            { x - 2, y - 5 }, { x + 2, y - 5 }, { x + 2, y - 2 }, { x + 5, y - 2 },
            { x + 5, y + 2 }, { x + 2, y + 2 }, { x + 2, y + 5 }, { x - 2, y + 5 },
            { x - 2, y + 2 }, { x - 5, y + 2 }, { x - 5, y - 2 }, { x - 2, y - 2 } }, hudRgb(64, 255, 126), pen);
    }
    else if (weapon) {
        canvas.polygon({ { x, y - 5 }, { x + 5, y + 4 }, { x - 5, y + 4 } }, hudRgb(58, 223, 255), pen);
    }
    else {
        canvas.polygon({ { x, y - 5 }, { x + 5, y }, { x, y + 5 }, { x - 5, y } }, keyColor(info.keyId), pen);
    }
}

} // namespace

void addEvent(EventLog& log, std::string text, std::uint64_t nowMs)
{
    log.push_back({ std::move(text), nowMs });
    while (log.size() > kLoggedEvents) {
        log.pop_front();
    }
}

void HudImages::loadPortraits(const std::string& directory, const Loader& load)
{
    m_portraits.clear();
    for (const auto* name : { "100", "80", "60", "40", "20", "5", "0" }) {
        const auto file = directory + "hud/player_status/status_" + name;
        auto image = load(file + ".bmp");
        if (!image) {
            image = load(file + ".png");
        }
        if (!image) {
            m_portraits.clear();
            return;
        }
        m_portraits.push_back(std::move(image));
    }
}

const Texture* HudImages::portrait(double healthFraction) const noexcept
{
    if (m_portraits.empty()) {
        return nullptr;
    }
    constexpr std::array thresholds{ 0.90, 0.70, 0.50, 0.30, 0.10, 0.0 };
    const auto index = std::find_if(thresholds.begin(), thresholds.end(),
        [healthFraction](double threshold) { return healthFraction > threshold; }) - thresholds.begin();
    return m_portraits[static_cast<std::size_t>(index)].get();
}

const Texture* HudImages::key(const std::string& keyId, const std::string& directory, const Loader& load)
{
    const auto name = lowerCopy(keyId);
    if (name.empty()) {
        return nullptr;
    }
    const auto [entry, added] = m_keys.try_emplace(name);
    if (added) {
        for (const auto& folder : { "item_key_" + name, "item_" + name + "_key" }) {
            for (const auto* size : { "256", "128" }) {
                if (!entry->second) {
                    entry->second = load(directory + "sprites/items/" + folder + "/" + size + "/front.png");
                }
            }
        }
    }
    return entry->second.get();
}

HudColor keyColor(const std::string& keyId)
{
    const auto name = lowerCopy(keyId);
    const auto has = [&name](const char* color) { return name.find(color) != std::string::npos; };
    return has("green") ? hudRgb(74, 224, 100)
        : has("blue") ? hudRgb(78, 158, 255)
        : has("red") ? hudRgb(242, 74, 66)
        : has("yellow") ? hudRgb(250, 218, 74)
        : hudRgb(255, 238, 120);
}

void drawHudLabel(HudCanvas& canvas, HudRect bounds, const std::string& text, HudColor color, bool alignRight)
{
    constexpr int padding = 8;
    const auto width = std::min(bounds.width(), canvas.textWidth(text, HudFont::Small) + 2 * padding);
    if (alignRight) {
        bounds.left = bounds.right - width;
    }
    else {
        bounds.right = bounds.left + width;
    }
    canvas.fill(bounds, hudRgb(15, 19, 23));
    bounds.left += padding;
    bounds.right -= padding;
    canvas.textIn(bounds, text, color, HudFont::Small);
}

void drawHudSlot(HudCanvas& canvas, const HudRect& slot, HudColor border, bool emphasized)
{
    canvas.fill(slot, kSlotColor);
    canvas.frame(slot, { border, emphasized ? 2 : 1 });
}

void drawHudSlotImage(HudCanvas& canvas, const HudRect& slot, const Texture& image)
{
    canvas.icon(image, fitInside(image, { slot.left + 4, slot.top + 4, slot.right - 4, slot.bottom - 4 }), kSlotColor);
}

void drawHudKey(HudCanvas& canvas, const HudRect& slot, const std::string& keyId, const Texture* image)
{
    const auto color = keyColor(keyId);
    drawHudSlot(canvas, slot, color, false);
    if (image) {
        drawHudSlotImage(canvas, slot, *image);
    }
    else {
        drawDrawnKey(canvas, slot, color);
    }
}

void drawMinimap(HudCanvas& canvas, int left, int top, int size, const MinimapView& view)
{
    const auto& map = view.map;
    const auto rows = static_cast<int>(map.getRowCount());
    const auto columns = static_cast<int>(map.getColCount());
    if (rows <= 0 || columns <= 0) {
        return;
    }

    const HudRect frame{ left, top, left + size, top + size };
    canvas.fill(frame, hudRgb(10, 12, 14));
    const auto cellSize = std::max(1.0,
        std::min(static_cast<double>(size) / columns, static_cast<double>(size) / rows));
    const auto mapWidth = static_cast<int>(std::round(cellSize * columns));
    const auto mapHeight = static_cast<int>(std::round(cellSize * rows));
    const auto mapLeft = left + (size - mapWidth) / 2;
    const auto mapTop = top + (size - mapHeight) / 2;

    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const HudRect cell{
                mapLeft + static_cast<int>(std::floor(column * cellSize)),
                mapTop + static_cast<int>(std::floor(row * cellSize)),
                mapLeft + static_cast<int>(std::ceil((column + 1) * cellSize)),
                mapTop + static_cast<int>(std::ceil((row + 1) * cellSize))
            };
            canvas.fill(cell, cellColor(map, row, column));
            if (const auto* block = map.blockAtCell(row, column); block && block->door.enabled) {
                drawDoorMarker(canvas, cell, map.doorOpenAmountAt(row, column), block->door.requiredKey);
            }
            if (view.lifts.startsAt(view.layer, map, row, column)) {
                drawLiftMarker(canvas, cell);
            }
        }
    }

    // Slanted and round walls.
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const auto* block = map.blockAtCell(row, column);
            if (!block) continue;
            for (const auto& wall : block->wallSegments) {
                if (!wall.collision || wall.bottom >= static_cast<int>(map.getCellDy())) continue;
                const auto at = [&](const std::array<float, 2>& end) {
                    return HudPoint{ mapLeft + static_cast<int>(std::lround((column + end[0]) * cellSize)),
                        mapTop + static_cast<int>(std::lround((row + end[1]) * cellSize)) };
                };
                canvas.line({ at(wall.from), at(wall.to) }, { hudRgb(168, 172, 178), 2 });
            }
        }
    }

    canvas.frame(frame, { hudRgb(230, 210, 150) });
    constexpr auto compass = hudRgb(255, 225, 120);
    canvas.text(left + size / 2 - 4, top + 3, "N", compass, HudFont::Small);
    canvas.text(left + size / 2 - 4, top + size - 15, "S", compass, HudFont::Small);
    canvas.text(left + 4, top + size / 2 - 7, "W", compass, HudFont::Small);
    canvas.text(left + size - 12, top + size / 2 - 7, "E", compass, HudFont::Small);

    const auto place = [&](double x, double y) {
        return HudPoint{
            mapLeft + static_cast<int>(std::round(x / std::max(1.0, static_cast<double>(map.getMaxX())) * mapWidth)),
            mapTop + static_cast<int>(std::round(y / std::max(1.0, static_cast<double>(map.getMaxY())) * mapHeight))
        };
    };
    const auto dot = [&canvas](HudPoint at, int radius, HudColor color, HudColor border) {
        canvas.ellipse({ at.x - radius, at.y - radius, at.x + radius + 1, at.y + radius + 1 }, color, { border });
    };

    if (view.kit.mapShowsActors) {
        for (const auto& actor : view.combat.actors) {
            const auto* sprite = view.sprites.get(actor.spriteIndex);
            if (!actor.dead && !actor.harmless() && (actor.maxHealth <= 0.0 || actor.health > 0.0) && sprite && sprite->visible) {
                dot(place(sprite->x, sprite->y), 3, hudRgb(255, 118, 36), hudRgb(40, 8, 0));
            }
        }
        for (const auto& info : view.combat.props) {
            const auto* sprite = view.sprites.get(info.spriteIndex);
            if (!info.consumed && sprite && sprite->visible) {
                drawSupply(canvas, view.combat, info, place(sprite->x, sprite->y), view.kit.mapShowsSupplies);
            }
        }
    }

    const auto& player = view.player;
    const auto at = place(player.getX(), player.getY());
    dot(at, 4, hudRgb(240, 48, 48), hudRgb(0, 0, 0));
    const auto ray = (player.getAlpha() + player.degHalfVisual()) % player.deg360();
    const auto heading = static_cast<double>(ray) / player.deg360() * std::numbers::pi * 2.0;
    canvas.line({ at, {
        at.x + static_cast<int>(std::round(std::cos(heading) * 15.0)),
        at.y + static_cast<int>(std::round(std::sin(heading) * 15.0)) } }, { hudRgb(255, 235, 80), 2 });
}

void drawHud(HudCanvas& canvas, const HudRect& viewport, const HudView& view)
{
    const auto width = viewport.width();
    const auto height = viewport.height();
    if (width < 240 || height < 180) {
        return;
    }
    constexpr int lineHeight = 24;
    const auto margin = std::clamp(height / 50, 8, 28);
    const auto left = viewport.left + margin;
    const auto top = viewport.top + margin;
    const auto right = viewport.right - margin;
    const auto bottom = viewport.bottom - margin;
    const auto panelWidth = std::clamp(width / 4, 100, 260);

    auto lineTop = top;
    for (const auto& [text, color] : { std::pair{ &view.objective, kAccentColor },
             std::pair{ &view.guide, kGuideColor }, std::pair{ &view.performance, kLabelColor } }) {
        if (!text->empty()) {
            drawHudLabel(canvas, { left, lineTop, left + std::clamp(width * 2 / 5, 100, 420), lineTop + lineHeight }, *text, color);
            lineTop += lineHeight + 4;
        }
    }

    const auto& kit = view.minimap.kit;
    auto clockTop = top;
    if (kit.mapUnlocked && !view.mapProjected) {
        const auto size = std::min(panelWidth, std::clamp(height / 6, 90, 180));
        canvas.beginClip({ right - size, top, right, top + size });
        drawMinimap(canvas, right - size, top, size, view.minimap);
        canvas.endClip();
        clockTop += size + 4;
    }
    drawHudLabel(canvas, { right - panelWidth, clockTop, right, clockTop + lineHeight },
        "TIME " + view.clock, kLabelColor, true);

    auto statusLeft = left;
    if (view.portrait) {
        constexpr int size = 2 * lineHeight;
        canvas.picture(*view.portrait, { left, bottom - size, left + size, bottom });
        statusLeft += size + 6;
    }
    const auto& stats = view.life.stats;
    drawHudLabel(canvas, { statusLeft, bottom - 2 * lineHeight, statusLeft + panelWidth, bottom - lineHeight },
        "ENERGY " + wholeNumber(stats.health) + "/" + wholeNumber(stats.maxHealth),
        stats.health / std::max(1.0, stats.maxHealth) < 0.35 ? kAlarmColor : kLabelColor);
    drawHudLabel(canvas, { statusLeft, bottom - lineHeight, statusLeft + panelWidth, bottom },
        view.mission.empty() ? "LIVES " + std::to_string(view.life.livesRemaining) : view.mission, kAccentColor);

    if (const auto& log = view.minimap.map.messageLog(); log.enabled) {
        const auto messageWidth = std::clamp(width / 3, 100, 400);
        auto messageBottom = bottom - 2 * lineHeight - 8;
        auto remaining = std::clamp(log.maxLines, 1, 2);
        for (auto event = view.events.rbegin();
            event != view.events.rend() && remaining-- > 0 && view.nowMs - event->timeMs <= std::max(kMessageMs, kCharacterMs * event->text.size()); ++event) {
            constexpr int margins = 16;
            const auto lines = wrapText(canvas, event->text, messageWidth - margins, HudFont::Small);
            for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
                drawHudLabel(canvas, { left, messageBottom - lineHeight, left + messageWidth, messageBottom },
                    *line, kLabelColor);
                messageBottom -= lineHeight;
            }
            messageBottom -= 4;
        }
    }

    auto keyBottom = bottom;
    if (const auto* weapon = view.arsenal.active(); weapon && weapon->usesAmmo()) {
        drawHudLabel(canvas, { right - panelWidth, bottom - lineHeight, right, bottom },
            "AMMO " + std::to_string(weapon->ammoInMagazine()) + "/" + std::to_string(weapon->totalAmmo()),
            weapon->ammoInMagazine() > 0 ? kLabelColor : kAlarmColor, true);
        keyBottom -= lineHeight + 6;
    }
    if (kit.flashlight) {
        const bool limited = view.minimap.map.flashlightBatterySeconds() > 0.0;
        std::string light = kit.flashlightOn ? "LIGHT ON" : "LIGHT OFF";
        if (limited) {
            light += " " + wholeNumber(std::ceil(kit.flashlightCharge * 100.0)) + "%";
        }
        drawHudLabel(canvas, { right - panelWidth, keyBottom - lineHeight, right, keyBottom },
            light, limited && kit.flashlightCharge < 0.25 ? kAlarmColor : kit.flashlightOn ? kAccentColor : kLabelColor, true);
        keyBottom -= lineHeight + 6;
    }
    constexpr int keySize = 26;
    constexpr int keySpacing = keySize + 4;
    const auto keyCount = static_cast<int>(kit.keys.size());
    if (keyCount > panelWidth / keySpacing) {
        drawHudLabel(canvas, { right - panelWidth, keyBottom - lineHeight, right, keyBottom },
            "KEYS " + std::to_string(keyCount), kAccentColor, true);
        return;
    }
    auto keyLeft = right - keyCount * keySpacing + 4;
    for (const auto& key : kit.keys) {
        drawHudKey(canvas, { keyLeft, keyBottom - keySize, keyLeft + keySize, keyBottom }, key,
            view.keyImage ? view.keyImage(key) : nullptr);
        keyLeft += keySpacing;
    }
}

void drawLifeMessage(HudCanvas& canvas, const HudRect& viewport, const PlayerLife& life)
{
    if (life.alive() && !life.gameOver) {
        return;
    }
    const std::string message = life.gameOver ? "GAME OVER - ENTER TO RESTART"
        : life.unlimitedAttempts ? "RETURNING TO THE ENTRANCE" : "RESTORING RECOVERY DATA";
    canvas.text(viewport.left + (viewport.width() - canvas.textWidth(message, HudFont::Small)) / 2,
        viewport.top + viewport.height() / 2 - 8, message, hudRgb(255, 210, 210), HudFont::Small);
}

LiftButtons drawLiftPanel(HudCanvas& canvas, const HudRect& viewport,
    const Lifts& lifts, const PlayerKit& kit, const std::string& currentLayer)
{
    LiftButtons buttons;
    const auto& floors = lifts.layerOrder();
    if (!lifts.panel().visible || floors.empty() || viewport.width() < 240 || viewport.height() < 180) {
        return buttons;
    }

    constexpr int rowHeight = 29;
    constexpr int chromeHeight = 84;
    const auto selectedFloor = lifts.panel().selectedIndex;
    const auto visible = std::min(floors.size(),
        static_cast<std::size_t>((viewport.height() - chromeHeight - 12) / rowHeight));
    const auto first = std::min(selectedFloor, floors.size() - visible);
    const auto panel = centered(viewport, std::min(560, viewport.width() - 48),
        chromeHeight + static_cast<int>(visible) * rowHeight);
    canvas.fill(panel, kPanelColor);
    canvas.frame(panel, { hudRgb(120, 86, 214) });
    canvas.text(panel.left + 18, panel.top + 12, "ELEVATOR", kAccentColor, HudFont::Large);

    auto y = panel.top + 45;
    for (auto floor = first; floor < first + visible; ++floor) {
        const auto& layer = floors[floor];
        const bool current = layer == currentLayer;
        const auto* route = lifts.routeTo(layer, kit);
        const bool locked = route && !kit.opens(route->requiredKey);
        const HudRect button{ panel.left + 10, y, panel.right - 10, y + rowHeight - 3 };
        buttons.emplace_back(button, floor);
        canvas.fill(button, floor == selectedFloor ? hudRgb(54, 43, 92) : hudRgb(32, 38, 49));
        const auto note = current ? "  [Current floor]"
            : !route ? "  [No direct route]"
            : locked ? "  [" + route->requiredKey + " key]" : std::string();
        canvas.textIn({ button.left + 8, button.top, button.right - 8, button.bottom },
            std::to_string(floor + 1) + ". " + lifts.displayName(layer) + note,
            current ? hudRgb(130, 220, 185) : locked ? hudRgb(235, 130, 110)
                : route ? hudRgb(245, 240, 218) : hudRgb(145, 153, 165), HudFont::Large);
        y += rowHeight;
    }
    canvas.textIn({ panel.left + 18, y + 3, panel.right - 18, panel.bottom - 5 },
        "Click a floor   1-9   Arrows + Enter", hudRgb(170, 179, 193), HudFont::Large);
    return buttons;
}

void drawSavePointPanel(HudCanvas& canvas, const HudRect& viewport)
{
    if (viewport.width() < 240 || viewport.height() < 160) {
        return;
    }
    const auto panel = centered(viewport, std::min(520, viewport.width() - 48), 150);
    canvas.fill(panel, kPanelColor);
    canvas.frame(panel, { hudRgb(55, 156, 118) });
    canvas.text(panel.left + 18, panel.top + 18, "RECOVERY STATION", kAccentColor, HudFont::Large);
    canvas.text(panel.left + 18, panel.top + 58, "Secure recovery data?", hudRgb(230, 230, 230), HudFont::Large);
    canvas.text(panel.left + 18, panel.bottom - 32, "Enter: confirm   Esc: cancel", hudRgb(150, 158, 170), HudFont::Large);
}
