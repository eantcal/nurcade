// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <windows.h>

#include <string>

// Draws the HUD with GDI. Restores the device context when it goes away.
class GdiHudCanvas final : public HudCanvas {
public:
    explicit GdiHudCanvas(HDC dc);
    GdiHudCanvas(const GdiHudCanvas&) = delete;
    GdiHudCanvas& operator=(const GdiHudCanvas&) = delete;
    ~GdiHudCanvas() override;

    void fill(const HudRect& area, HudColor color) override;
    void frame(const HudRect& area, HudPen pen) override;
    void ellipse(const HudRect& area, std::optional<HudColor> fill, HudPen pen) override;
    void polygon(const std::vector<HudPoint>& corners, std::optional<HudColor> fill, HudPen pen) override;
    void line(const std::vector<HudPoint>& points, HudPen pen) override;
    int measure(const std::string& text, HudFont font) override;
    void write(int x, int y, const std::string& text, HudColor color, HudFont font) override;
    void writeIn(const HudRect& area, const std::string& text, HudColor color, HudFont font) override;
    void picture(const Texture& image, const HudRect& area) override;
    void icon(const Texture& image, const HudRect& area, HudColor background) override;
    void beginClip(const HudRect& area) override;
    void endClip() override;

    // For texts drawn without a canvas. The font lives as long as the program.
    static HFONT font(HudFont font);
    static std::wstring fontFamily(HudFont font);

private:
    HDC m_dc = nullptr;
    int m_state = 0;
};
