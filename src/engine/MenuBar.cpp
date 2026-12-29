// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "MenuBar.h"

#include <algorithm>
#include <cctype>

namespace {

constexpr int kRowHeight = 25;
constexpr int kLineHeight = 9;
constexpr int kPadding = 12;
constexpr int kMarkWidth = 18;
constexpr int kShortcutGap = 28;

constexpr HudColor kBarColor = hudRgb(24, 28, 36);
constexpr HudColor kPanelColor = hudRgb(18, 22, 30);
constexpr HudColor kSelectionColor = hudRgb(54, 43, 92);
constexpr HudColor kBorderColor = hudRgb(120, 86, 214);
constexpr HudColor kLineColor = hudRgb(62, 68, 82);
constexpr HudColor kTextColor = hudRgb(236, 238, 242);
constexpr HudColor kShortcutColor = hudRgb(170, 179, 193);
constexpr HudColor kDisabledColor = hudRgb(110, 117, 129);
constexpr HudColor kMarkColor = hudRgb(255, 220, 88);

int rowHeight(const MenuItem& item) noexcept
{
    return item.text.empty() ? kLineHeight : kRowHeight;
}

char upper(char letter) noexcept
{
    return static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
}

} // namespace

void MenuBar::update(std::vector<Menu> menus)
{
    m_menus = std::move(menus);
    if (m_open && *m_open >= m_menus.size()) {
        close();
    }
    if (m_selected && !selectable(*m_selected)) {
        m_selected.reset();
    }
}

void MenuBar::show(std::size_t menu) noexcept
{
    m_open = menu;
    m_selected.reset();
    m_itemAreas.clear();
}

void MenuBar::open() noexcept
{
    if (!m_menus.empty()) {
        show(0);
    }
}

bool MenuBar::open(char initial) noexcept
{
    for (std::size_t menu = 0; menu < m_menus.size(); ++menu) {
        if (!m_menus[menu].title.empty() && upper(translated(m_menus[menu].title).front()) == upper(initial)) {
            show(menu);
            return true;
        }
    }
    return false;
}

void MenuBar::close() noexcept
{
    m_open.reset();
    m_selected.reset();
    m_itemAreas.clear();
}

bool MenuBar::selectable(std::size_t item) const noexcept
{
    if (!m_open) {
        return false;
    }
    const auto& items = m_menus[*m_open].items;
    return item < items.size() && !items[item].text.empty() && items[item].enabled;
}

void MenuBar::moveSelection(int direction) noexcept
{
    const auto count = m_menus[*m_open].items.size();
    // Without a selection, down starts from the first item and up from the last.
    auto item = m_selected.value_or(direction > 0 ? count - 1 : 0);
    for (std::size_t tried = 0; tried < count; ++tried) {
        item = (item + (direction > 0 ? 1 : count - 1)) % count;
        if (selectable(item)) {
            m_selected = item;
            return;
        }
    }
}

void MenuBar::run(std::size_t item)
{
    const auto action = m_menus[*m_open].items[item].run; // The action may replace the menus.
    close();
    if (action) {
        action();
    }
}

void MenuBar::press(Key key)
{
    if (!m_open) {
        return;
    }
    switch (key) {
    case Key::Left:
        show((*m_open + m_menus.size() - 1) % m_menus.size());
        break;
    case Key::Right:
        show((*m_open + 1) % m_menus.size());
        break;
    case Key::Up:
        moveSelection(-1);
        break;
    case Key::Down:
        moveSelection(1);
        break;
    case Key::Enter:
        if (m_selected) {
            run(*m_selected);
        }
        break;
    case Key::Escape:
        close();
        break;
    }
}

std::optional<std::size_t> MenuBar::find(const Areas& areas, HudPoint point) noexcept
{
    for (const auto& [area, index] : areas) {
        if (area.contains(point)) {
            return index;
        }
    }
    return std::nullopt;
}

void MenuBar::pointAt(HudPoint point) noexcept
{
    if (!m_open) {
        return;
    }
    if (const auto menu = find(m_titleAreas, point)) {
        if (menu != m_open) {
            show(*menu);
        }
    }
    else if (const auto item = find(m_itemAreas, point); item && selectable(*item)) {
        m_selected = item;
    }
}

bool MenuBar::click(HudPoint point)
{
    if (const auto menu = find(m_titleAreas, point)) {
        menu == m_open ? close() : show(*menu);
        return true;
    }
    if (!m_open) {
        return false;
    }
    if (const auto item = find(m_itemAreas, point); item && selectable(*item)) {
        run(*item);
    }
    else if (!m_panel.contains(point)) {
        close();
    }
    return true;
}

void MenuBar::draw(HudCanvas& canvas, const HudRect& view)
{
    m_titleAreas.clear();
    m_itemAreas.clear();
    const auto bottom = std::min(view.bottom, view.top + height);
    canvas.fill({ view.left, view.top, view.right, bottom }, kBarColor);
    auto left = view.left;
    auto panelLeft = left;
    for (std::size_t menu = 0; menu < m_menus.size(); ++menu) {
        const auto& title = m_menus[menu].title;
        const HudRect area{ left, view.top, left + canvas.textWidth(title, HudFont::Small) + 2 * kPadding, bottom };
        if (area.right > view.right) {
            break;
        }
        if (menu == m_open) {
            canvas.fill(area, kSelectionColor);
            panelLeft = left;
        }
        canvas.textIn({ area.left + kPadding, area.top, area.right - kPadding, area.bottom },
            title, kTextColor, HudFont::Small);
        m_titleAreas.emplace_back(area, menu);
        left = area.right;
    }
    if (m_open) {
        drawItems(canvas, { view.left, bottom, view.right, view.bottom }, panelLeft);
    }
}

void MenuBar::drawItems(HudCanvas& canvas, const HudRect& view, int left)
{
    const auto& items = m_menus[*m_open].items;
    int textWidth = 0;
    int shortcutWidth = 0;
    for (const auto& item : items) {
        textWidth = std::max(textWidth, canvas.textWidth(item.text, HudFont::Small));
        if (!item.shortcut.empty()) {
            shortcutWidth = std::max(shortcutWidth, kShortcutGap + canvas.textWidth(item.shortcut, HudFont::Small));
        }
    }
    const auto width = std::min(view.width(), 2 * kPadding + kMarkWidth + textWidth + shortcutWidth);
    left = std::max(view.left, std::min(left, view.right - width));

    // A long menu starts further down, so that the selection stays visible.
    const auto available = view.height() - 2;
    std::size_t first = 0;
    if (m_selected) {
        int needed = 0;
        for (std::size_t item = 0; item <= *m_selected; ++item) {
            needed += rowHeight(items[item]);
        }
        while (first < *m_selected && needed > available) {
            needed -= rowHeight(items[first++]);
        }
    }
    auto last = first;
    int used = 0;
    while (last < items.size() && used + rowHeight(items[last]) <= available) {
        used += rowHeight(items[last++]);
    }

    m_panel = { left, view.top, left + width, view.top + used + 2 };
    if (used == 0) {
        return;
    }
    canvas.fill(m_panel, kPanelColor);
    canvas.frame(m_panel, { kBorderColor });
    auto top = m_panel.top + 1;
    for (auto index = first; index < last; ++index) {
        const auto& item = items[index];
        const HudRect row{ m_panel.left + 1, top, m_panel.right - 1, top + rowHeight(item) };
        top = row.bottom;
        if (item.text.empty()) {
            const auto middle = (row.top + row.bottom) / 2;
            canvas.fill({ row.left + 6, middle, row.right - 6, middle + 1 }, kLineColor);
            continue;
        }
        if (index == m_selected) {
            canvas.fill(row, kSelectionColor);
        }
        const auto markLeft = row.left + kPadding - 1;
        if (item.checked) {
            const auto middle = (row.top + row.bottom) / 2;
            canvas.ellipse({ markLeft, middle - 4, markLeft + 8, middle + 4 }, kMarkColor, { kMarkColor });
        }
        const auto right = row.right - kPadding + 1;
        canvas.textIn({ markLeft + kMarkWidth, row.top, right, row.bottom },
            item.text, item.enabled ? kTextColor : kDisabledColor, HudFont::Small);
        if (!item.shortcut.empty()) {
            const auto shortcutLeft = right - canvas.textWidth(item.shortcut, HudFont::Small);
            canvas.textIn({ shortcutLeft, row.top, right, row.bottom },
                item.shortcut, item.enabled ? kShortcutColor : kDisabledColor, HudFont::Small);
        }
        m_itemAreas.emplace_back(row, index);
    }
}
