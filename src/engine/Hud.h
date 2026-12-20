// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class Arsenal;
class Combat;
class Lifts;
class Player;
class SpriteCollection;
class WorldMap;
struct PlayerKit;
struct PlayerLife;

struct EventLogLine {
    std::string text;
    std::uint64_t timeMs = 0;
};
using EventLog = std::deque<EventLogLine>; // The last messages, newest at the end.

void addEvent(EventLog& log, std::string text, std::uint64_t nowMs);

// The pictures of the HUD, read from the world folder.
class HudImages {
public:
    // Returns null for files that do not exist.
    using Loader = std::function<std::shared_ptr<Texture>(const std::string& file)>;

    // Reads the portraits of the player. A world without all of them shows none.
    void loadPortraits(const std::string& directory, const Loader& load);
    const Texture* portrait(double healthFraction) const noexcept; // May be null.

    const Texture* key(const std::string& keyId, const std::string& directory, const Loader& load); // May be null.
    void forgetKeys() noexcept { m_keys.clear(); }

private:
    std::vector<std::shared_ptr<Texture>> m_portraits; // From healthy to dead.
    std::map<std::string, std::shared_ptr<Texture>> m_keys;
};

// What the floor map shows.
struct MinimapView {
    const WorldMap& map;
    const Player& player;
    const SpriteCollection& sprites;
    const Combat& combat;
    const PlayerKit& kit;
    const Lifts& lifts;
    const std::string& layer;
};

struct HudView {
    MinimapView minimap; // Drawn when the player has found the map.
    bool mapProjected = false; // The guide shows it instead.
    const PlayerLife& life;
    const Arsenal& arsenal;
    const EventLog& events;
    std::uint64_t nowMs = 0;
    std::function<const Texture*(const std::string& keyId)> keyImage;
    const Texture* portrait = nullptr;
    std::string clock;
    // Empty lines are left out.
    std::string objective;
    std::string guide;
    std::string performance;
    std::string mission; // Takes the place of the lives.
};

HudColor keyColor(const std::string& keyId);

// A line of text on a dark box that fits it.
void drawHudLabel(HudCanvas& canvas, HudRect bounds, const std::string& text, HudColor color, bool alignRight = false);

void drawHudSlot(HudCanvas& canvas, const HudRect& slot, HudColor border, bool emphasized);
void drawHudSlotImage(HudCanvas& canvas, const HudRect& slot, const Texture& image);
void drawHudKey(HudCanvas& canvas, const HudRect& slot, const std::string& keyId, const Texture* image);

void drawMinimap(HudCanvas& canvas, int left, int top, int size, const MinimapView& view);

// The overlays around a view that fills the window.
void drawHud(HudCanvas& canvas, const HudRect& viewport, const HudView& view);

// Tells a dead player what comes next.
void drawLifeMessage(HudCanvas& canvas, const HudRect& viewport, const PlayerLife& life);

// The floor list of a lift. Returns the button of every floor that it shows.
using LiftButtons = std::vector<std::pair<HudRect, std::size_t>>;
LiftButtons drawLiftPanel(HudCanvas& canvas, const HudRect& viewport,
    const Lifts& lifts, const PlayerKit& kit, const std::string& currentLayer);

void drawSavePointPanel(HudCanvas& canvas, const HudRect& viewport);
