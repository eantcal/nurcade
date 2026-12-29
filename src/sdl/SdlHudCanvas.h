// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <memory>
#include <tuple>

// Draws the HUD with an SDL renderer, which must outlive the canvas. So must the images.
class SdlHudCanvas final : public HudCanvas {
public:
    explicit SdlHudCanvas(SDL_Renderer* renderer);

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

private:
    struct DestroyTexture {
        void operator()(SDL_Texture* texture) const noexcept { SDL_DestroyTexture(texture); }
    };
    using TextureHandle = std::unique_ptr<SDL_Texture, DestroyTexture>;

    static constexpr char32_t kFirstGlyph = ' ';
    static constexpr char32_t kLastGlyph = 0xff; // The letters of western Europe.
    struct Glyph {
        SDL_FRect source{};
        float left = 0.0f; // From the pen and the top of the line.
        float top = 0.0f;
        float advance = 0.0f;
    };
    struct Font {
        TextureHandle atlas; // Without it the text uses the small font built into SDL.
        std::array<Glyph, kLastGlyph - kFirstGlyph + 1> glyphs;
        int height = 0;
    };

    Font loadFont(HudFont font) const;
    const Font& fontFor(HudFont font) const noexcept { return m_fonts[static_cast<std::size_t>(font)]; }
    static const Glyph& glyph(const Font& font, char32_t character) noexcept;
    void setColor(HudColor color);
    void fillShape(const std::vector<SDL_FPoint>& corners, HudColor color);
    void drawImage(const Texture& image, const HudRect& area, bool blend);

    SDL_Renderer* m_renderer;
    std::array<Font, 4> m_fonts; // By HudFont.
    std::map<std::tuple<const Texture*, int, int>, TextureHandle> m_images; // At the size they are drawn.
};
