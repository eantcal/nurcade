// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Language.h"
#include "Texture.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using HudColor = std::uint32_t; // 0xRRGGBB

constexpr HudColor hudRgb(int red, int green, int blue) noexcept
{
    return static_cast<HudColor>(red << 16 | green << 8 | blue);
}

struct HudPoint {
    int x = 0;
    int y = 0;
};

// The right and bottom edges are outside.
struct HudRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const noexcept { return right - left; }
    int height() const noexcept { return bottom - top; }
    bool contains(HudPoint point) const noexcept
    {
        return point.x >= left && point.x < right && point.y >= top && point.y < bottom;
    }
};

enum class HudFont {
    Small, // Fixed pitch, for the overlays.
    Large, // For the panels that wait for an answer.
    Table, // Fixed pitch, for the mission summary.
    Title
};

// The TrueType files of a game, by HudFont. An empty one leaves the font of the system.
// Set them before the first text. The name of each file is also the name of its font.
inline std::array<std::filesystem::path, 4>& hudFontFiles()
{
    static std::array<std::filesystem::path, 4> files;
    return files;
}

struct HudPen {
    HudColor color = 0;
    int width = 1;
};

// The drawing operations that the HUD needs. Each player implements them with its own graphics library.
// Every text of the game passes through here, so this is where it takes the language of the player.
class HudCanvas {
public:
    virtual ~HudCanvas() = default;

    virtual void fill(const HudRect& area, HudColor color) = 0;
    virtual void frame(const HudRect& area, HudPen pen) = 0;
    // Both may be hollow.
    virtual void ellipse(const HudRect& area, std::optional<HudColor> fill, HudPen pen) = 0;
    virtual void polygon(const std::vector<HudPoint>& corners, std::optional<HudColor> fill, HudPen pen) = 0;
    virtual void line(const std::vector<HudPoint>& points, HudPen pen) = 0;

    int textWidth(const std::string& text, HudFont font) { return measure(translated(text), font); }
    void text(int x, int y, const std::string& text, HudColor color, HudFont font) { write(x, y, translated(text), color, font); }
    // One line, centered from top to bottom and shortened with dots when it does not fit.
    void textIn(const HudRect& area, const std::string& text, HudColor color, HudFont font)
    {
        writeIn(area, translated(text), color, font);
    }

    virtual void picture(const Texture& image, const HudRect& area) = 0; // Ignores transparency.
    virtual void icon(const Texture& image, const HudRect& area, HudColor background) = 0;

    // Limits the drawing to an area until endClip().
    virtual void beginClip(const HudRect& area) = 0;
    virtual void endClip() = 0;

protected:
    // These receive UTF-8, already in the right language.
    virtual int measure(const std::string& text, HudFont font) = 0;
    virtual void write(int x, int y, const std::string& text, HudColor color, HudFont font) = 0;
    virtual void writeIn(const HudRect& area, const std::string& text, HudColor color, HudFont font) = 0;
};

// Breaks a paragraph into lines of the given width, in the language of the player.
std::vector<std::string> wrapText(HudCanvas& canvas, const std::string& text, int width, HudFont font);
