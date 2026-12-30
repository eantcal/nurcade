// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "CampaignMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>

namespace {

using Spot = GameInfo::Spot;

constexpr double kShotAt = 1.0; // Seconds.
constexpr double kRouteAt = 2.3;
constexpr double kArrivalAt = 4.0;
constexpr double kSmokeSeconds = 1.8;

constexpr auto kAmber = hudRgb(255, 190, 80);
constexpr auto kSpent = hudRgb(176, 134, 72);
constexpr auto kInk = hudRgb(16, 16, 20);

HudColor mix(HudColor from, HudColor to, double share)
{
    const auto channel = [&](int shift) {
        const auto a = static_cast<int>(from >> shift & 255), b = static_cast<int>(to >> shift & 255);
        return static_cast<int>(std::lround(std::lerp(a, b, std::clamp(share, 0.0, 1.0))));
    };
    return hudRgb(channel(16), channel(8), channel(0));
}

// Turns the shares of the picture into points of the screen.
struct Sheet {
    HudRect area;
    double unit; // A hundredth of the width.

    HudPoint at(const Spot& spot, double across = 0.0, double down = 0.0) const
    {
        return { area.left + static_cast<int>(std::lround(spot.x * area.width() + across * unit)),
            area.top + static_cast<int>(std::lround(spot.y * area.height() + down * unit)) };
    }
    int size(double units) const { return std::max(1, static_cast<int>(std::lround(units * unit))); }
    HudRect around(const Spot& spot, double radius) const
    {
        const auto centre = at(spot);
        const auto r = size(radius);
        return { centre.x - r, centre.y - r, centre.x + r + 1, centre.y + r + 1 };
    }
};

// A hole with torn edges and cracks. The same place always looks the same.
void drawHole(HudCanvas& canvas, const Sheet& sheet, const Spot& spot, unsigned seed)
{
    std::mt19937 random(seed * 7919u + 17u);
    const auto between = [&random](double low, double high) { return low + (high - low) * (random() % 1000) / 999.0; };
    constexpr int cracks = 8;
    for (int crack = 0; crack < cracks; ++crack) {
        auto angle = 2.0 * std::numbers::pi * (crack + between(-0.3, 0.3)) / cracks;
        double x = 0.0, y = 0.0;
        std::vector<HudPoint> points{ sheet.at(spot) };
        const auto pieces = 2 + static_cast<int>(random() % 2);
        for (int piece = 0; piece < pieces; ++piece) {
            const auto length = between(0.9, 1.6);
            x += std::cos(angle) * length;
            y += std::sin(angle) * length;
            points.push_back(sheet.at(spot, x, y));
            angle += between(-0.5, 0.5);
        }
        canvas.line(points, { kInk, sheet.size(0.14) });
    }
    const auto ragged = [&](double radius) {
        std::vector<HudPoint> points;
        constexpr int corners = 14;
        for (int corner = 0; corner < corners; ++corner) {
            const auto angle = 2.0 * std::numbers::pi * corner / corners;
            const auto reach = radius * between(0.78, 1.2);
            points.push_back(sheet.at(spot, std::cos(angle) * reach, std::sin(angle) * reach));
        }
        return points;
    };
    canvas.polygon(ragged(1.3), hudRgb(196, 184, 168), { hudRgb(92, 82, 78), 1 });
    canvas.polygon(ragged(0.9), hudRgb(4, 4, 6), { hudRgb(40, 34, 34), 1 });
}

// Puffs that rise, grow and take the colour of the dusk, since nothing here is see-through.
void drawSmoke(HudCanvas& canvas, const Sheet& sheet, const Spot& spot, double since)
{
    constexpr int puffs = 9;
    constexpr double life = 1.1;
    for (int puff = puffs - 1; puff >= 0; --puff) {
        const auto age = (since - puff * (kSmokeSeconds - life) / puffs) / life;
        if (age <= 0.0 || age >= 1.0) {
            continue;
        }
        const auto rise = 7.5 * age;
        const auto centre = sheet.at(spot, std::sin(rise * 0.7 + puff * 1.9) * (0.25 + rise * 0.13), -rise);
        // It swells first and then thins out to nothing.
        const auto r = sheet.size(1.25 * std::sin(std::numbers::pi * std::sqrt(age)));
        const auto color = mix(hudRgb(214, 210, 208), hudRgb(92, 80, 96), age * 1.2);
        canvas.ellipse({ centre.x - r, centre.y - r, centre.x + r + 1, centre.y + r + 1 }, color, { mix(color, kInk, 0.22), 1 });
    }
}

// Only this share of the way.
void drawRoute(HudCanvas& canvas, const Sheet& sheet, const std::vector<Spot>& way, double share, HudColor color)
{
    std::vector<HudPoint> corners;
    double length = 0.0;
    for (const auto& spot : way) {
        corners.push_back(sheet.at(spot));
        if (corners.size() > 1) {
            const auto& last = corners[corners.size() - 2];
            length += std::hypot(corners.back().x - last.x, corners.back().y - last.y);
        }
    }
    const auto dash = 0.95 * sheet.unit, step = 1.6 * sheet.unit;
    const auto at = [&](double distance) {
        for (std::size_t i = 1; i < corners.size(); ++i) {
            const auto dx = corners[i].x - corners[i - 1].x, dy = corners[i].y - corners[i - 1].y;
            const auto piece = std::hypot(dx, dy);
            if (distance <= piece || i + 1 == corners.size()) {
                const auto part = piece > 0.0 ? std::min(1.0, distance / piece) : 0.0;
                return HudPoint{ corners[i - 1].x + static_cast<int>(std::lround(dx * part)),
                    corners[i - 1].y + static_cast<int>(std::lround(dy * part)) };
            }
            distance -= piece;
        }
        return corners.front();
    };
    if (step < 1.0) {
        return;
    }
    // It starts and ends at the edge of the two marks.
    const auto end = (length - 1.6 * sheet.unit) * share;
    for (const auto& [ink, width] : { std::pair{ kInk, 0.62 }, std::pair{ color, 0.34 } }) {
        for (auto start = 1.9 * sheet.unit; start < end; start += step) {
            canvas.line({ at(start), at(std::min(end, start + dash)) }, { ink, sheet.size(width) });
        }
    }
}

} // namespace

void CampaignMap::open(const GameInfo& game, std::shared_ptr<Texture> picture, std::size_t completed)
{
    m_places = game.places;
    m_open = !m_places.empty();
    m_title = game.title;
    m_picture = std::move(picture);
    m_completed = std::min(completed, m_places.size());
    m_shot = m_completed == 0;
    m_time = m_shot ? kArrivalAt : 0.0;
}

bool CampaignMap::finished() const noexcept
{
    return m_time >= (m_completed < m_places.size() ? kArrivalAt : kRouteAt);
}

CampaignMap::Event CampaignMap::advance(double seconds)
{
    if (!m_open) {
        return Event::None;
    }
    m_time += seconds;
    if (!m_shot && m_time >= kShotAt) {
        m_shot = true;
        return Event::Shot;
    }
    return Event::None;
}

bool CampaignMap::press() noexcept
{
    if (!m_open || finished()) {
        return m_open;
    }
    m_shot = true;
    m_time = kArrivalAt;
    return false;
}

void CampaignMap::draw(HudCanvas& canvas, const HudRect& area) const
{
    if (!m_open || area.width() <= 0 || area.height() <= 0) {
        return;
    }
    canvas.fill(area, hudRgb(8, 8, 12));
    // The whole picture is always in view: every edge of it may hold a mission.
    const bool drawn = m_picture && !m_picture->empty();
    const auto wide = drawn ? static_cast<double>(m_picture->width()) / m_picture->height() : 16.0 / 9.0;
    const auto width = std::min(area.width(), static_cast<int>(std::lround(area.height() * wide)));
    const auto height = std::min(area.height(), static_cast<int>(std::lround(area.width() / wide)));
    const auto since = m_time - kShotAt;
    const bool struck = m_completed > 0 && m_shot;
    Sheet sheet{ { area.left + (area.width() - width) / 2, area.top + (area.height() - height) / 2, 0, 0 }, width / 100.0 };
    if (struck && since < 0.35) {
        const auto force = (1.0 - since / 0.35) * 0.45 * sheet.unit;
        sheet.area.left += static_cast<int>(std::lround(std::sin(since * 95.0) * force));
        sheet.area.top += static_cast<int>(std::lround(std::cos(since * 70.0) * force));
    }
    sheet.area.right = sheet.area.left + width;
    sheet.area.bottom = sheet.area.top + height;
    canvas.beginClip(area);
    if (drawn) {
        canvas.picture(*m_picture, sheet.area);
    }

    for (std::size_t index = 1; index < m_places.size() && index <= m_completed; ++index) {
        const bool current = index == m_completed;
        const auto share = current ? std::clamp((m_time - kRouteAt) / (kArrivalAt - kRouteAt), 0.0, 1.0) : 1.0;
        auto way = m_places[index].route;
        way.insert(way.begin(), m_places[index - 1].at);
        way.push_back(m_places[index].at);
        drawRoute(canvas, sheet, way, share, current ? kAmber : kSpent);
    }

    const auto font = area.width() >= 1500 ? HudFont::Large : HudFont::Small;
    const auto tall = font == HudFont::Large ? 34 : 24;
    const bool arrived = finished();
    const auto active = arrived ? m_completed : m_completed - 1; // Where the player looks.
    for (std::size_t index = 0; index < m_places.size(); ++index) {
        const auto& place = m_places[index];
        const auto& at = place.at;
        const auto number = (index < 9 ? "0" : "") + std::to_string(index + 1);
        const auto digits = canvas.textWidth(number, font), letters = canvas.textWidth(place.name, font);
        const auto half = (digits + letters + 34) / 2;
        auto centre = place.label ? sheet.at(*place.label) : sheet.at(at, 0.0, -4.5);
        centre.x = std::clamp(centre.x, area.left + half + 4, std::max(area.left + half + 4, area.right - half - 4));
        const HudRect box{ centre.x - half, centre.y - tall / 2, centre.x + half, centre.y + tall / 2 };
        const bool lit = index == active;
        const auto color = lit ? kAmber : kSpent;
        canvas.line({ centre, sheet.at(at) }, { color, lit ? 2 : 1 });
        if (index < m_completed - (struck ? 0 : 1) && m_completed > 0) {
            drawHole(canvas, sheet, at, static_cast<unsigned>(index));
        }
        else {
            if (lit && arrived) {
                const auto beat = std::fmod(m_time, 1.1) / 1.1;
                canvas.ellipse(sheet.around(at, 0.6 + 2.2 * beat), std::nullopt, { mix(kAmber, hudRgb(60, 44, 40), beat), 2 });
            }
            canvas.ellipse(sheet.around(at, 0.62), lit && (!arrived || std::fmod(m_time, 0.55) < 0.35) ? kAmber : hudRgb(70, 54, 36), { kInk, 2 });
        }
        canvas.fill(box, kInk);
        canvas.frame(box, { color, lit ? 2 : 1 });
        canvas.textIn({ box.left + 12, box.top, box.left + 14 + digits, box.bottom }, number, color, font);
        canvas.textIn({ box.right - 12 - letters, box.top, box.right - 6, box.bottom }, place.name,
            lit ? hudRgb(244, 244, 246) : hudRgb(176, 178, 186), font);
    }

    if (struck && since < kSmokeSeconds) {
        const auto& at = m_places[m_completed - 1].at;
        if (since < 0.09) {
            std::vector<HudPoint> flash;
            for (int corner = 0; corner < 16; ++corner) {
                const auto angle = std::numbers::pi * corner / 8.0;
                const auto reach = corner % 2 ? 1.6 : 4.6;
                flash.push_back(sheet.at(at, std::cos(angle) * reach, std::sin(angle) * reach));
            }
            canvas.polygon(flash, hudRgb(255, 244, 206), { hudRgb(255, 176, 70), 2 });
        }
        else {
            drawSmoke(canvas, sheet, at, since);
        }
    }
    canvas.endClip();

    const auto centred = [&](int y, const std::string& text, HudColor color, HudFont face) {
        const auto x = (area.left + area.right - canvas.textWidth(text, face)) / 2;
        canvas.text(x + 2, y + 2, text, 0, face);
        canvas.text(x, y, text, color, face);
    };
    const auto top = area.top + std::max(10, area.height() / 40);
    centred(top, m_title, hudRgb(236, 232, 224), HudFont::Title);
    centred(top + 52, m_completed == m_places.size() && arrived ? "The campaign is complete" : "Campaign map",
        hudRgb(226, 96, 62), HudFont::Large);
    if (arrived) {
        const std::string prompt = "Enter: go on";
        const auto half = canvas.textWidth(prompt, HudFont::Large) / 2 + 18;
        const auto middle = (area.left + area.right) / 2, low = area.bottom - std::max(12, area.height() / 40);
        canvas.fill({ middle - half, low - 36, middle + half, low }, kInk);
        centred(low - 32, prompt, kAmber, HudFont::Large);
    }
}

std::optional<std::size_t> missionsBefore(const GameInfo& game, const std::filesystem::path& world)
{
    const auto place = std::find_if(game.places.begin(), game.places.end(),
        [&](const GameInfo::Place& one) { return one.world == world.filename().string(); });
    return place == game.places.end() ? std::nullopt : std::optional(static_cast<std::size_t>(place - game.places.begin()));
}
