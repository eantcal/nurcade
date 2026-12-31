// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "TitleScreen.h"

#include "GameInfo.h"
#include "LogoPicture.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kItemHeight = 38;
constexpr int kMenuWidth = 420;
constexpr int kBands = 48; // Of the background without a picture.
constexpr auto kPlain = hudRgb(206, 212, 220);
constexpr auto kChosen = hudRgb(255, 196, 92);
constexpr auto kHint = hudRgb(168, 178, 190);

constexpr HudColor bandColor(int band)
{
    return hudRgb(10 + band / 2, 14 + band / 4, 22 + band / 6);
}

// The hint and the error have their lines below the menu.
int menuBottom(const HudRect& area)
{
    return area.bottom - std::max(24, area.height() / 14) - 60;
}

// The pictures behind may be bright.
void shadowed(HudCanvas& canvas, int x, int y, const std::string& text, HudColor color, HudFont font)
{
    canvas.text(x + 2, y + 2, text, hudRgb(0, 0, 0), font);
    canvas.text(x, y, text, color, font);
}

} // namespace

void TitleScreen::open(const GameInfo& game, std::shared_ptr<Texture> background, std::string savedGame,
    std::shared_ptr<Texture> logo)
{
    m_open = true;
    m_title = game.title;
    m_subtitle = game.subtitle;
    m_background = std::move(background);
    m_logo = std::move(logo);
    m_logoArea = {};
    m_saved = std::move(savedGame);
    m_error.clear();
    show(Page::Main);
}

void TitleScreen::show(Page page)
{
    m_page = page;
    m_places.clear();
    m_selected = page == Page::Difficulty ? static_cast<std::size_t>(m_difficulty) : 0;
}

std::vector<TitleScreen::Item> TitleScreen::items(const Options& options) const
{
    std::vector<Item> items;
    switch (m_page) {
    case Page::Main:
        if (!m_saved.empty()) {
            items.push_back({ "Continue", m_saved, Action::Continue });
        }
        items.push_back({ "New game", {}, Action::None, Page::Difficulty });
        items.push_back({ "Options", {}, Action::None, Page::Options });
        items.push_back({ "Quit", {}, Action::Quit });
        break;
    case Page::Difficulty:
        for (const auto& rules : kDifficulties) {
            items.push_back({ rules.name, rules.description, Action::NewGame });
        }
        items.push_back({ "Back" });
        break;
    case Page::Options: {
        const auto state = [](bool on) { return on ? "On" : "Off"; };
        if (hasTranslation()) {
            // In its own language, so that everybody finds theirs.
            items.push_back({ "Language", {}, Action::Language, {}, language() == Language::Italian ? "Italiano" : "English" });
        }
        items.push_back({ "Fullscreen", {}, Action::Fullscreen, {}, state(options.fullscreen) });
        items.push_back({ "Background music", {}, Action::Music, {}, state(options.music) });
        items.push_back({ "Sound effects", {}, Action::Effects, {}, state(options.effects) });
        items.push_back({ "Back" });
        break;
    }
    }
    return items;
}

TitleScreen::Action TitleScreen::press(Key key)
{
    if (!m_open) {
        return Action::None;
    }
    const auto items = this->items({});
    const auto count = items.size();
    switch (key) {
    case Key::Up:
        m_selected = (m_selected + count - 1) % count;
        break;
    case Key::Down:
        m_selected = (m_selected + 1) % count;
        break;
    case Key::Escape:
        show(Page::Main);
        break;
    case Key::Enter: {
        m_error.clear();
        const auto item = items[m_selected];
        if (item.action == Action::None) {
            show(item.page);
        }
        else if (item.action == Action::NewGame) {
            m_difficulty = static_cast<Difficulty>(m_selected);
        }
        return item.action;
    }
    }
    return Action::None;
}

void TitleScreen::pointAt(HudPoint point)
{
    const auto place = std::find_if(m_places.begin(), m_places.end(),
        [point](const HudRect& area) { return area.contains(point); });
    if (place != m_places.end()) {
        m_selected = static_cast<std::size_t>(place - m_places.begin());
    }
}

TitleScreen::Action TitleScreen::click(HudPoint point)
{
    pointAt(point);
    return m_selected < m_places.size() && m_places[m_selected].contains(point) ? press(Key::Enter) : Action::None;
}

void TitleScreen::drawBackground(HudCanvas& canvas, const HudRect& area) const
{
    if (!m_background || m_background->empty()) {
        for (int band = 0; band < kBands; ++band) {
            canvas.fill({ area.left, area.top + area.height() * band / kBands,
                area.right, area.top + area.height() * (band + 1) / kBands }, bandColor(band));
        }
        return;
    }
    // Covers the area. What is left over goes from the right and from top and bottom: the menu stands on the left.
    const auto scale = std::max(static_cast<double>(area.width()) / m_background->width(),
        static_cast<double>(area.height()) / m_background->height());
    const auto width = static_cast<int>(std::ceil(m_background->width() * scale));
    const auto height = static_cast<int>(std::ceil(m_background->height() * scale));
    const auto top = area.top - (height - area.height()) / 2;
    canvas.beginClip(area);
    canvas.picture(*m_background, { area.left, top, area.left + width, top + height });
    canvas.endClip();
}

void TitleScreen::drawLogo(HudCanvas& canvas, const HudRect& area, int left)
{
    // It stays where it is on every page, so it leaves room for the longest menu.
    const auto longest = kItemHeight * static_cast<int>(std::size(kDifficulties) + 1);
    const auto top = area.top + area.height() / 16;
    const auto bottom = menuBottom(area) - longest - 60;
    const auto place = fitted(*m_logo, { left, top, left + area.width() / 2, bottom });
    if (place.width() <= 0 || place.height() <= 0) {
        return;
    }
    if (place.left != m_logoArea.left || place.top != m_logoArea.top || place.right != m_logoArea.right || place.bottom != m_logoArea.bottom) {
        m_logoArea = place;
        m_logoPicture = logoPicture(*m_logo, place.width(), place.height(), [&](int row) {
            // The band that covers this row, as they are drawn.
            const auto y = place.top - area.top + row;
            auto band = y * kBands / area.height();
            while (band + 1 < kBands && area.height() * (band + 1) / kBands <= y) {
                ++band;
            }
            return bandColor(band);
        });
    }
    canvas.picture(m_logoPicture, place);
}

void TitleScreen::draw(HudCanvas& canvas, const HudRect& area, const Options& options)
{
    m_places.clear();
    if (!m_open || area.width() <= 0 || area.height() <= 0) {
        return;
    }
    drawBackground(canvas, area);

    const auto items = this->items(options);
    const auto left = area.left + std::max(24, area.width() / 16);
    const auto right = std::min(area.right - 16, left + kMenuWidth);
    auto y = menuBottom(area) - kItemHeight * static_cast<int>(items.size());
    if (!m_background && m_logo && !m_logo->empty()) {
        drawLogo(canvas, area, left);
    }
    else if (!m_background) {
        shadowed(canvas, left, area.top + area.height() / 8, m_title, hudRgb(240, 244, 249), HudFont::Title);
    }
    const std::string heading = m_page == Page::Main ? m_subtitle : m_page == Page::Options ? "Options" : "Choose the difficulty";
    shadowed(canvas, left, y - 46, heading, hudRgb(120, 225, 240), HudFont::Large);

    for (std::size_t index = 0; index < items.size(); ++index) {
        const auto& item = items[index];
        const bool chosen = index == m_selected;
        const HudRect place{ left - 14, y, right, y + kItemHeight };
        if (chosen) {
            canvas.fill({ place.left, y + 5, place.left + 4, y + kItemHeight - 9 }, kChosen);
        }
        shadowed(canvas, left, y + 4, item.text, chosen ? kChosen : kPlain, HudFont::Large);
        if (!item.value.empty()) {
            shadowed(canvas, right - canvas.textWidth(item.value, HudFont::Large), y + 4, item.value,
                chosen ? kChosen : kHint, HudFont::Large);
        }
        m_places.push_back(place);
        y += kItemHeight;
    }
    const auto& below = m_error.empty() ? items[m_selected].hint : m_error;
    if (!below.empty()) {
        shadowed(canvas, left, y + 14, below, m_error.empty() ? kHint : hudRgb(240, 120, 110), HudFont::Small);
    }
}
