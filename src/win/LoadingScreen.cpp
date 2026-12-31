// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "LoadingScreen.h"

#include "Language.h"
#include "GdiHudCanvas.h"
#include "LogoPicture.h"
#include "WideText.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <type_traits>

namespace {

constexpr COLORREF kTop = RGB(10, 16, 24);
constexpr COLORREF kBottom = RGB(24, 44, 58);
constexpr COLORREF kTrack = RGB(38, 56, 70);
constexpr COLORREF kBar = RGB(70, 190, 215);
constexpr COLORREF kGlint = RGB(190, 240, 250);

struct ObjectDeleter {
    void operator()(HGDIOBJ object) const noexcept { DeleteObject(object); }
};
template <typename Handle>
using GdiObject = std::unique_ptr<std::remove_pointer_t<Handle>, ObjectDeleter>;

COLORREF mix(COLORREF from, COLORREF to, double amount)
{
    const auto channel = [amount](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * amount)); };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
        channel(GetBValue(from), GetBValue(to)));
}

void fill(HDC dc, const RECT& area, COLORREF color)
{
    SetBkColor(dc, color);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &area, nullptr, 0, nullptr);
}

void centeredText(HDC dc, int width, int top, int height, int weight, COLORREF color, const std::string& text)
{
    const GdiObject<HFONT> font(CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, ANSI_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
        GdiHudCanvas::fontFamily(HudFont::Title).c_str()));
    const auto previous = SelectObject(dc, font.get());
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    RECT area{ 0, top, width, top + height * 3 / 2 };
    DrawTextW(dc, wideText(text).c_str(), -1, &area, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, previous);
}

} // namespace

LoadingScreen::LoadingScreen(HWND window, std::shared_ptr<Texture> logo, std::string title)
    : m_window(window)
    , m_logo(std::move(logo))
    , m_title(std::move(title))
{
    present(0.0, 0.0);
    m_painter = std::jthread([this](std::stop_token stop) {
        using namespace std::chrono_literals;
        const auto start = std::chrono::steady_clock::now();
        double shown = 0.0;
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(16ms);
            {
                const std::scoped_lock lock(m_mutex);
                shown += (m_fraction - shown) * 0.12;
            }
            present(shown, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        }
    });
}

void LoadingScreen::report(double fraction, const std::string& stage)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_fraction = std::clamp(fraction, m_fraction, 1.0); // Never goes back.
        m_stage = translated(stage);
    }
    // Windows whitens a window that does not look at its messages for five seconds.
    MSG message;
    PeekMessage(&message, nullptr, 0, 0, PM_NOREMOVE);
}

void LoadingScreen::present(double fraction, double seconds)
{
    RECT client{};
    if (!GetClientRect(m_window, &client) || client.right <= 0 || client.bottom <= 0) {
        return;
    }
    std::string stage;
    {
        const std::scoped_lock lock(m_mutex);
        stage = m_stage;
    }
    const auto dc = GetDC(m_window);
    if (!dc) {
        return;
    }
    if (const auto memory = CreateCompatibleDC(dc)) {
        if (const GdiObject<HBITMAP> bitmap(CreateCompatibleBitmap(dc, client.right, client.bottom)); bitmap) {
            const auto previous = SelectObject(memory, bitmap.get());
            draw(memory, client.right, client.bottom, fraction, stage, seconds);
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, previous);
        }
        DeleteDC(memory);
    }
    ReleaseDC(m_window, dc);
}

void LoadingScreen::draw(HDC dc, int width, int height, double fraction, const std::string& stage, double seconds)
{
    constexpr int bands = 64;
    const auto bandColor = [](int band) { return mix(kTop, kBottom, static_cast<double>(band) / (bands - 1)); };
    for (int band = 0; band < bands; ++band) {
        fill(dc, { 0, height * band / bands, width, height * (band + 1) / bands },
            bandColor(band));
    }

    const auto unit = (std::max)(1, (std::min)(width, height) / 40);
    const auto middle = height / 2;
    const bool hasLogo = m_logo && !m_logo->empty();
    const bool wide = hasLogo && m_logo->width() * 2 > m_logo->height() * 3;
    if (hasLogo) {
        auto place = fitted(*m_logo, wide ? HudRect{ 0, 0, (std::min)(width * 9 / 10, unit * 34), unit * 15 } : HudRect{ 0, 0, unit * 10, unit * 10 });
        const auto left = (width - place.width()) / 2, top = middle + (wide ? unit / 2 - place.height() : -unit * 16);
        place = { left, top, left + place.width(), top + place.height() };
        if (place.left != m_logoArea.left || place.top != m_logoArea.top || place.right != m_logoArea.right || place.bottom != m_logoArea.bottom) {
            m_logoArea = place;
            m_logoPicture = logoPicture(*m_logo, place.width(), place.height(), [&](int row) {
                int band = std::clamp((top + row) * bands / height, 0, bands - 1);
                while (band + 1 < bands && height * (band + 1) / bands <= top + row) {
                    ++band;
                }
                const auto color = bandColor(band);
                return hudRgb(GetRValue(color), GetGValue(color), GetBValue(color));
            });
        }
        GdiHudCanvas(dc).picture(m_logoPicture, place);
    }
    if (!wide) {
        centeredText(dc, width, middle - unit * 5, unit * 4, FW_BOLD, RGB(240, 246, 250), m_title);
    }

    const auto barWidth = (std::min)(width * 3 / 4, unit * 28);
    const auto thickness = (std::max)(3, unit / 3);
    const auto left = (width - barWidth) / 2;
    const auto top = middle + unit * 3;
    fill(dc, { left, top, left + barWidth, top + thickness }, kTrack);
    const auto done = static_cast<int>(std::lround(barWidth * std::clamp(fraction, 0.0, 1.0)));
    fill(dc, { left, top, left + done, top + thickness }, kBar);
    // A glint runs along the whole track, to show life when a step is long.
    const auto glint = barWidth / 6;
    const auto glintLeft = left - glint + static_cast<int>(std::fmod(seconds / 1.6, 1.0) * (barWidth + glint));
    for (int x = (std::max)(left, glintLeft); x < (std::min)(left + barWidth, glintLeft + glint); ++x) {
        const auto strength = std::sin((x - glintLeft) * 3.14159265 / glint);
        const bool filled = x < left + done;
        fill(dc, { x, top, x + 1, top + thickness },
            mix(filled ? kBar : kTrack, kGlint, strength * (filled ? 0.8 : 0.25)));
    }

    const auto dots = std::string(static_cast<std::size_t>(std::fmod(seconds * 2.0, 4.0)), '.');
    centeredText(dc, width, top + unit * 3 / 2, unit * 5 / 4, FW_NORMAL, RGB(150, 175, 190), stage + dots);
}
