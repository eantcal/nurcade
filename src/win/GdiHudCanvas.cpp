// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "GdiHudCanvas.h"

#include "WideText.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace {

struct DeleteGdiObject {
    void operator()(HGDIOBJ object) const noexcept { DeleteObject(object); }
};
template<class Handle>
using GdiHandle = std::unique_ptr<std::remove_pointer_t<Handle>, DeleteGdiObject>;

COLORREF gdiColor(HudColor color) noexcept
{
    return RGB(color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff);
}

// Selects the pen and brush of one shape.
class ShapeScope {
public:
    ShapeScope(HDC dc, std::optional<HudColor> fill, HudPen pen)
        : m_dc(dc)
        , m_pen(CreatePen(PS_SOLID, pen.width, gdiColor(pen.color)))
        , m_brush(fill ? CreateSolidBrush(gdiColor(*fill)) : nullptr)
        , m_previousPen(SelectObject(dc, m_pen.get()))
        , m_previousBrush(SelectObject(dc, m_brush ? m_brush.get() : GetStockObject(NULL_BRUSH)))
    {
    }
    ShapeScope(const ShapeScope&) = delete;
    ShapeScope& operator=(const ShapeScope&) = delete;
    ~ShapeScope()
    {
        SelectObject(m_dc, m_previousBrush);
        SelectObject(m_dc, m_previousPen);
    }

private:
    HDC m_dc;
    GdiHandle<HPEN> m_pen;
    GdiHandle<HBRUSH> m_brush;
    HGDIOBJ m_previousPen;
    HGDIOBJ m_previousBrush;
};

RECT gdiRect(const HudRect& area) noexcept
{
    return { area.left, area.top, area.right, area.bottom };
}

std::vector<POINT> gdiPoints(const std::vector<HudPoint>& points)
{
    std::vector<POINT> result;
    result.reserve(points.size());
    for (const auto& point : points) {
        result.push_back({ point.x, point.y });
    }
    return result;
}

// The fonts never change: mapping one for every frame would be a waste.
HFONT gdiFont(HudFont font)
{
    static const GdiHandle<HFONT> smallFont(CreateFontA(
        -13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Consolas"));
    static const GdiHandle<HFONT> largeFont(CreateFontA(
        -22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"));
    static const GdiHandle<HFONT> tableFont(CreateFontA(
        -19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas"));
    static const GdiHandle<HFONT> titleFont(CreateFontA(
        -30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"));
    switch (font) {
    case HudFont::Large: return largeFont.get();
    case HudFont::Table: return tableFont.get();
    case HudFont::Title: return titleFont.get();
    default: return smallFont.get();
    }
}

void stretchPixels(HDC dc, const HudRect& area, int width, int height, const Texture::Pixel* pixels)
{
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(dc, area.left, area.top, area.width(), area.height(),
        0, 0, width, height, pixels, &info, DIB_RGB_COLORS, SRCCOPY);
}

bool drawable(const Texture& image, const HudRect& area) noexcept
{
    return !image.empty() && area.width() > 0 && area.height() > 0;
}

} // namespace

GdiHudCanvas::GdiHudCanvas(HDC dc)
    : m_dc(dc)
    , m_state(SaveDC(dc))
{
    SetBkMode(m_dc, TRANSPARENT);
}

GdiHudCanvas::~GdiHudCanvas()
{
    if (m_state) {
        RestoreDC(m_dc, m_state);
    }
}

void GdiHudCanvas::fill(const HudRect& area, HudColor color)
{
    const GdiHandle<HBRUSH> brush(CreateSolidBrush(gdiColor(color)));
    const auto rect = gdiRect(area);
    FillRect(m_dc, &rect, brush.get());
}

void GdiHudCanvas::frame(const HudRect& area, HudPen pen)
{
    const ShapeScope shape(m_dc, std::nullopt, pen);
    Rectangle(m_dc, area.left, area.top, area.right, area.bottom);
}

void GdiHudCanvas::ellipse(const HudRect& area, std::optional<HudColor> fill, HudPen pen)
{
    const ShapeScope shape(m_dc, fill, pen);
    Ellipse(m_dc, area.left, area.top, area.right, area.bottom);
}

void GdiHudCanvas::polygon(const std::vector<HudPoint>& corners, std::optional<HudColor> fill, HudPen pen)
{
    const ShapeScope shape(m_dc, fill, pen);
    const auto points = gdiPoints(corners);
    Polygon(m_dc, points.data(), static_cast<int>(points.size()));
}

void GdiHudCanvas::line(const std::vector<HudPoint>& points, HudPen pen)
{
    if (points.empty()) {
        return;
    }
    const ShapeScope shape(m_dc, std::nullopt, pen);
    MoveToEx(m_dc, points.front().x, points.front().y, nullptr);
    for (std::size_t index = 1; index < points.size(); ++index) {
        LineTo(m_dc, points[index].x, points[index].y);
    }
}

int GdiHudCanvas::measure(const std::string& text, HudFont font)
{
    SelectObject(m_dc, gdiFont(font));
    SIZE size{};
    const auto wide = wideText(text);
    GetTextExtentPoint32W(m_dc, wide.c_str(), static_cast<int>(wide.size()), &size);
    return size.cx;
}

void GdiHudCanvas::write(int x, int y, const std::string& text, HudColor color, HudFont font)
{
    SelectObject(m_dc, gdiFont(font));
    SetTextColor(m_dc, gdiColor(color));
    const auto wide = wideText(text);
    TextOutW(m_dc, x, y, wide.c_str(), static_cast<int>(wide.size()));
}

void GdiHudCanvas::writeIn(const HudRect& area, const std::string& text, HudColor color, HudFont font)
{
    SelectObject(m_dc, gdiFont(font));
    SetTextColor(m_dc, gdiColor(color));
    auto bounds = gdiRect(area);
    const auto wide = wideText(text);
    DrawTextW(m_dc, wide.c_str(), static_cast<int>(wide.size()), &bounds,
        DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

void GdiHudCanvas::picture(const Texture& image, const HudRect& area)
{
    if (!drawable(image, area)) {
        return;
    }
    const auto previousMode = SetStretchBltMode(m_dc, HALFTONE);
    POINT previousOrigin{};
    SetBrushOrgEx(m_dc, 0, 0, &previousOrigin);
    stretchPixels(m_dc, area, static_cast<int>(image.width()), static_cast<int>(image.height()), image.pixels());
    SetBrushOrgEx(m_dc, previousOrigin.x, previousOrigin.y, nullptr);
    SetStretchBltMode(m_dc, previousMode);
}

void GdiHudCanvas::icon(const Texture& image, const HudRect& area, HudColor background)
{
    if (!drawable(image, area)) {
        return;
    }
    const auto width = static_cast<std::uint64_t>(area.width());
    const auto height = static_cast<std::uint64_t>(area.height());
    std::vector<Texture::Pixel> pixels;
    pixels.reserve(static_cast<std::size_t>(width * height));
    for (std::uint64_t y = 0; y < height; ++y) {
        for (std::uint64_t x = 0; x < width; ++x) {
            const auto source = image.getPixel(static_cast<std::uint32_t>(x * image.width() / width),
                static_cast<std::uint32_t>(y * image.height() / height));
            const auto alpha = image.hasAlpha() ? source >> 24 : 255u;
            Texture::Pixel pixel = 0;
            for (const int shift : { 16, 8, 0 }) {
                pixel |= ((source >> shift & 0xff) * alpha + (background >> shift & 0xff) * (255 - alpha)) / 255 << shift;
            }
            pixels.push_back(pixel);
        }
    }
    stretchPixels(m_dc, area, area.width(), area.height(), pixels.data());
}

void GdiHudCanvas::beginClip(const HudRect& area)
{
    SaveDC(m_dc);
    IntersectClipRect(m_dc, area.left, area.top, area.right, area.bottom);
}

void GdiHudCanvas::endClip()
{
    RestoreDC(m_dc, -1);
}
