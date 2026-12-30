// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SdlHudCanvas.h"

#include <stb_image_resize2.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>

namespace {

constexpr int kAtlasSize = 512;

SDL_FRect sdlRect(const HudRect& area)
{
    return { static_cast<float>(area.left), static_cast<float>(area.top),
        static_cast<float>(area.width()), static_cast<float>(area.height()) };
}

SDL_FColor sdlColor(HudColor color)
{
    return { (color >> 16 & 0xff) / 255.0f, (color >> 8 & 0xff) / 255.0f, (color & 0xff) / 255.0f, 1.0f };
}

// The first installed font of those that distributions usually ship, or empty.
std::filesystem::path findFontFile(HudFont font)
{
    if (const auto& own = hudFontFiles()[static_cast<std::size_t>(font)]; !own.empty()) {
        return own;
    }
    const auto names = font == HudFont::Small || font == HudFont::Table
        ? std::vector<std::string>{ "dejavu/DejaVuSansMono-Bold.ttf", "liberation/LiberationMono-Bold.ttf" }
        : std::vector<std::string>{ "dejavu/DejaVuSans-Bold.ttf", "liberation/LiberationSans-Bold.ttf" };
    for (const auto* directory : { "/usr/share/fonts/truetype/", "/usr/share/fonts/", "/usr/share/fonts/TTF/" }) {
        for (const auto& name : names) {
            for (const auto& file : { directory + name, directory + name.substr(name.find('/') + 1) }) {
                std::error_code error;
                if (std::filesystem::is_regular_file(file, error)) {
                    return file;
                }
            }
        }
    }
    return {};
}

// A character in UTF-8 is one byte or a first byte with some of these.
bool isContinuation(char byte) noexcept
{
    return (static_cast<unsigned char>(byte) & 0xc0) == 0x80;
}

std::u32string characters(const std::string& text)
{
    std::u32string result;
    for (const auto letter : text) {
        const auto byte = static_cast<unsigned char>(letter);
        if (isContinuation(letter) && !result.empty()) {
            result.back() = result.back() << 6 | (byte & 0x3f);
        }
        else {
            result.push_back(byte < 0xc0 ? byte : byte < 0xe0 ? byte & 0x1f : byte < 0xf0 ? byte & 0x0f : byte & 0x07);
        }
    }
    return result;
}

std::vector<SDL_FPoint> ellipseCorners(const HudRect& area, float inset)
{
    constexpr int count = 24;
    const auto radiusX = std::max(0.5f, area.width() / 2.0f - inset);
    const auto radiusY = std::max(0.5f, area.height() / 2.0f - inset);
    std::vector<SDL_FPoint> corners;
    corners.reserve(count);
    for (int index = 0; index < count; ++index) {
        const auto angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(index) / count;
        corners.push_back({ (area.left + area.right) / 2.0f + std::cos(angle) * radiusX,
            (area.top + area.bottom) / 2.0f + std::sin(angle) * radiusY });
    }
    return corners;
}

} // namespace

SdlHudCanvas::SdlHudCanvas(SDL_Renderer* renderer)
    : m_renderer(renderer)
    , m_fonts{ loadFont(HudFont::Small), loadFont(HudFont::Large), loadFont(HudFont::Table), loadFont(HudFont::Title) }
{
}

SdlHudCanvas::Font SdlHudCanvas::loadFont(HudFont font) const
{
    constexpr std::array sizes{ 13.0f, 20.0f, 17.0f, 27.0f };
    const float size = sizes[static_cast<std::size_t>(font)];
    Font result;
    result.height = font == HudFont::Small ? SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE : 2 * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;

    std::ifstream input(findFontFile(font), std::ios::binary);
    const std::vector<char> bytes{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    stbtt_fontinfo info;
    if (bytes.empty() || !stbtt_InitFont(&info, data, stbtt_GetFontOffsetForIndex(data, 0))) {
        return result;
    }
    std::vector<unsigned char> coverage(kAtlasSize * kAtlasSize);
    std::array<stbtt_packedchar, kLastGlyph - kFirstGlyph + 1> packed{};
    stbtt_pack_context context;
    if (!stbtt_PackBegin(&context, coverage.data(), kAtlasSize, kAtlasSize, 0, 1, nullptr)) {
        return result;
    }
    const bool complete = stbtt_PackFontRange(&context, data, 0, STBTT_POINT_SIZE(size),
        static_cast<int>(kFirstGlyph), static_cast<int>(packed.size()), packed.data());
    stbtt_PackEnd(&context);

    std::vector<std::uint32_t> pixels(coverage.size());
    std::transform(coverage.begin(), coverage.end(), pixels.begin(),
        [](unsigned char alpha) { return static_cast<std::uint32_t>(alpha) << 24 | 0xffffffu; });
    TextureHandle atlas(complete ? SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STATIC, kAtlasSize, kAtlasSize) : nullptr);
    if (!atlas || !SDL_UpdateTexture(atlas.get(), nullptr, pixels.data(), kAtlasSize * 4)) {
        return result;
    }
    SDL_SetTextureBlendMode(atlas.get(), SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(atlas.get(), SDL_SCALEMODE_NEAREST);

    int ascent = 0;
    int descent = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, nullptr);
    const auto scale = stbtt_ScaleForMappingEmToPixels(&info, size);
    const auto baseline = std::round(static_cast<float>(ascent) * scale);
    result.height = static_cast<int>(baseline + std::ceil(static_cast<float>(-descent) * scale));
    for (std::size_t index = 0; index < packed.size(); ++index) {
        const auto& from = packed[index];
        result.glyphs[index] = {
            { static_cast<float>(from.x0), static_cast<float>(from.y0),
                static_cast<float>(from.x1 - from.x0), static_cast<float>(from.y1 - from.y0) },
            std::round(from.xoff), baseline + std::round(from.yoff), std::round(from.xadvance)
        };
    }
    result.atlas = std::move(atlas);
    return result;
}

const SdlHudCanvas::Glyph& SdlHudCanvas::glyph(const Font& font, char32_t character) noexcept
{
    const bool known = character >= kFirstGlyph && character <= kLastGlyph;
    return font.glyphs[static_cast<std::size_t>((known ? character : U'?') - kFirstGlyph)];
}

void SdlHudCanvas::setColor(HudColor color)
{
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(m_renderer, color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff, 255);
}

void SdlHudCanvas::fill(const HudRect& area, HudColor color)
{
    setColor(color);
    const auto rect = sdlRect(area);
    SDL_RenderFillRect(m_renderer, &rect);
}

void SdlHudCanvas::frame(const HudRect& area, HudPen pen)
{
    setColor(pen.color);
    for (int inset = 0; inset < pen.width; ++inset) {
        const auto rect = sdlRect({ area.left + inset, area.top + inset, area.right - inset, area.bottom - inset });
        SDL_RenderRect(m_renderer, &rect);
    }
}

// Every shape of the HUD can be seen whole from its center, so a fan of triangles covers it.
void SdlHudCanvas::fillShape(const std::vector<SDL_FPoint>& corners, HudColor color)
{
    SDL_FPoint center{};
    for (const auto& corner : corners) {
        center.x += corner.x / static_cast<float>(corners.size());
        center.y += corner.y / static_cast<float>(corners.size());
    }
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(corners.size() * 3);
    for (std::size_t index = 0; index < corners.size(); ++index) {
        for (const auto& point : { center, corners[index], corners[(index + 1) % corners.size()] }) {
            vertices.push_back({ point, sdlColor(color), {} });
        }
    }
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(m_renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), nullptr, 0);
}

void SdlHudCanvas::ellipse(const HudRect& area, std::optional<HudColor> fill, HudPen pen)
{
    if (fill) {
        fillShape(ellipseCorners(area, 0.0f), pen.color);
        fillShape(ellipseCorners(area, static_cast<float>(pen.width)), *fill);
        return;
    }
    auto outline = ellipseCorners(area, 0.5f);
    outline.push_back(outline.front());
    setColor(pen.color);
    SDL_RenderLines(m_renderer, outline.data(), static_cast<int>(outline.size()));
}

void SdlHudCanvas::polygon(const std::vector<HudPoint>& corners, std::optional<HudColor> fill, HudPen pen)
{
    if (corners.empty()) {
        return;
    }
    if (fill) {
        std::vector<SDL_FPoint> shape;
        shape.reserve(corners.size());
        for (const auto& corner : corners) {
            shape.push_back({ static_cast<float>(corner.x) + 0.5f, static_cast<float>(corner.y) + 0.5f });
        }
        fillShape(shape, *fill);
    }
    auto outline = corners;
    outline.push_back(corners.front());
    line(outline, pen);
}

void SdlHudCanvas::line(const std::vector<HudPoint>& points, HudPen pen)
{
    setColor(pen.color);
    // Thick lines are parallel copies, to the right and below.
    for (int offset = 0; offset < pen.width; ++offset) {
        for (const auto& [x, y] : { SDL_Point{ offset, 0 }, SDL_Point{ 0, offset } }) {
            std::vector<SDL_FPoint> path;
            path.reserve(points.size());
            for (const auto& point : points) {
                path.push_back({ static_cast<float>(point.x + x), static_cast<float>(point.y + y) });
            }
            SDL_RenderLines(m_renderer, path.data(), static_cast<int>(path.size()));
        }
    }
}

int SdlHudCanvas::measure(const std::string& text, HudFont font)
{
    const auto& used = fontFor(font);
    if (!used.atlas) {
        return static_cast<int>(text.size()) * used.height;
    }
    float width = 0.0f;
    for (const auto character : characters(text)) {
        width += glyph(used, character).advance;
    }
    return static_cast<int>(std::ceil(width));
}

void SdlHudCanvas::write(int x, int y, const std::string& text, HudColor color, HudFont font)
{
    const auto& used = fontFor(font);
    if (!used.atlas) {
        const auto scale = static_cast<float>(used.height) / SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
        setColor(color);
        SDL_SetRenderScale(m_renderer, scale, scale);
        SDL_RenderDebugText(m_renderer, static_cast<float>(x) / scale, static_cast<float>(y) / scale, text.c_str());
        SDL_SetRenderScale(m_renderer, 1.0f, 1.0f);
        return;
    }
    SDL_SetTextureColorMod(used.atlas.get(), color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff);
    auto pen = static_cast<float>(x);
    for (const auto character : characters(text)) {
        const auto& drawn = glyph(used, character);
        const SDL_FRect target{ pen + drawn.left, static_cast<float>(y) + drawn.top, drawn.source.w, drawn.source.h };
        SDL_RenderTexture(m_renderer, used.atlas.get(), &drawn.source, &target);
        pen += drawn.advance;
    }
}

void SdlHudCanvas::writeIn(const HudRect& area, const std::string& text, HudColor color, HudFont font)
{
    auto shown = text;
    while (!shown.empty() && measure(shown == text ? text : shown + "...", font) > area.width()) {
        while (isContinuation(shown.back())) {
            shown.pop_back();
        }
        shown.pop_back();
    }
    if (shown != text) {
        shown += "...";
    }
    write(area.left, area.top + (area.height() - fontFor(font).height) / 2, shown, color, font);
}

void SdlHudCanvas::drawImage(const Texture& image, const HudRect& area, bool blend)
{
    if (image.empty() || area.width() <= 0 || area.height() <= 0) {
        return;
    }
    const auto [entry, added] = m_images.try_emplace({ &image, area.width(), area.height() });
    if (added) {
        std::vector<Texture::Pixel> pixels(static_cast<std::size_t>(area.width()) * area.height());
        stbir_resize(image.pixels(), static_cast<int>(image.width()), static_cast<int>(image.height()), 0,
            pixels.data(), area.width(), area.height(), 0,
            STBIR_BGRA, STBIR_TYPE_UINT8, STBIR_EDGE_CLAMP, STBIR_FILTER_DEFAULT);
        const auto format = blend && image.hasAlpha() ? SDL_PIXELFORMAT_ARGB8888 : SDL_PIXELFORMAT_XRGB8888;
        entry->second.reset(SDL_CreateTexture(m_renderer, format, SDL_TEXTUREACCESS_STATIC, area.width(), area.height()));
        if (entry->second) {
            SDL_UpdateTexture(entry->second.get(), nullptr, pixels.data(), area.width() * 4);
        }
    }
    if (entry->second) {
        const auto target = sdlRect(area);
        SDL_RenderTexture(m_renderer, entry->second.get(), nullptr, &target);
    }
}

void SdlHudCanvas::picture(const Texture& image, const HudRect& area)
{
    drawImage(image, area, false);
}

void SdlHudCanvas::icon(const Texture& image, const HudRect& area, HudColor background)
{
    fill(area, background);
    drawImage(image, area, true);
}

void SdlHudCanvas::beginClip(const HudRect& area)
{
    const SDL_Rect rect{ area.left, area.top, area.width(), area.height() };
    SDL_SetRenderClipRect(m_renderer, &rect);
}

void SdlHudCanvas::endClip()
{
    SDL_SetRenderClipRect(m_renderer, nullptr);
}
