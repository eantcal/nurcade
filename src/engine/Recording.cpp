// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#include "Recording.h"

#include "JsonFields.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace {

constexpr HudColor kLight = hudRgb(112, 232, 255);
constexpr HudColor kText = hudRgb(214, 248, 255);
constexpr HudColor kDim = hudRgb(44, 120, 146);
constexpr HudColor kHeading = hudRgb(255, 208, 88);
constexpr HudColor kAlarm = hudRgb(255, 72, 56);

constexpr int kScreen = kRecordingWidth; // The rest is light from the lens.
constexpr double kLettersPerSecond = 15.0;
constexpr double kPageRest = 1.8; // Seconds after the last letter.
constexpr double kBreakingSeconds = 4.5;

std::size_t letters(const std::string& text)
{
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(),
        [](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
}

std::string firstLetters(const std::string& text, std::size_t count)
{
    std::size_t end = 0;
    while (end < text.size() && count > 0) {
        ++end;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) ++end;
        --count;
    }
    return text.substr(0, end);
}

// The same numbers on every computer.
double chance(std::uint32_t a, std::uint32_t b)
{
    auto h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffffu) / double(0x1000000);
}

// Turns bright into opaque, tears the lines of a damaged file and adds the beam of the lens.
void shine(Texture& image, double clock, double damage)
{
    const auto moment = static_cast<std::uint32_t>(clock * 14);
    const auto width = static_cast<int>(image.width()), height = static_cast<int>(image.height());
    const auto sweep = std::fmod(clock * 0.3, 1.0) * kScreen;
    std::vector<Texture::Pixel> row(static_cast<std::size_t>(width));
    for (int y = 0; y < height; ++y) {
        auto* line = image.pixels() + static_cast<std::size_t>(y) * width;
        if (y >= kScreen) {
            const auto down = double(y - kScreen) / (height - kScreen);
            const auto half = width / 2.0 * (0.96 - 0.93 * down);
            for (int x = 0; x < width; ++x) {
                const auto side = std::abs(x + 0.5 - width / 2.0) / half;
                const auto alpha = side < 1 ? (0.05 + 0.38 * down * down) * (1 - side * side * 0.6) : 0.0;
                line[x] = std::uint32_t(alpha * 255) << 24 | kLight;
            }
            continue;
        }
        const auto band = static_cast<std::uint32_t>(y / 9);
        const bool torn = damage > 0 && chance(band, moment) < damage * 0.55;
        const auto shift = torn ? static_cast<int>((chance(band + 977, moment) - 0.5) * 150 * damage) : 0;
        const bool lost = torn && chance(band + 311, moment) < damage * 0.45;
        std::copy(line, line + width, row.begin());
        const auto behind = std::fmod(sweep - y + kScreen, double(kScreen));
        const auto strength = (y % 3 < 2 ? 1.0 : 0.78) * (1.0 + 0.22 * std::max(0.0, 1 - behind / 46));
        for (int x = 0; x < width; ++x) {
            const auto from = (x + shift + width) % width;
            const auto pixel = row[static_cast<std::size_t>(from)];
            const int red = pixel >> 16 & 255, green = pixel >> 8 & 255, blue = pixel & 255;
            const auto bright = std::max({ red, green, blue }) / 255.0;
            auto color = bright > 0.02
                ? std::uint32_t(red / bright) << 16 | std::uint32_t(green / bright) << 8 | std::uint32_t(blue / bright) : kLight;
            auto alpha = 0.60 + 0.40 * bright; // Dark glass, so that the words stay readable in front of a lamp.
            if (bright <= 0.12) color = hudRgb(3, 22, 34);
            else alpha = std::min(1.0, alpha * strength);
            if (lost) {
                const auto noise = chance(static_cast<std::uint32_t>(x / 3) + band * 512, moment + y % 3);
                color = noise > 0.6 ? kLight : hudRgb(3, 22, 34);
                alpha = 0.35 + 0.5 * noise;
            }
            line[x] = std::uint32_t(std::clamp(alpha, 0.0, 1.0) * 255) << 24 | (color & 0xffffff);
        }
    }
    image.setHasAlpha(true);
}

} // namespace

Recordings readRecordings(const nlohmann::json& world)
{
    Recordings result;
    const auto list = world.find("recordings");
    if (list == world.end() || !list->is_object()) {
        return result;
    }
    for (const auto& [id, entry] : list->items()) {
        if (!entry.is_object()) continue;
        Recording recording;
        recording.title = readJsonString(entry, "title", {});
        recording.subtitle = readJsonString(entry, "subtitle", {});
        recording.readable = std::clamp(readJsonDouble(entry, "readable", 1.0), 0.0, 1.0);
        recording.found = readJsonString(entry, "found", {});
        recording.after = readJsonString(entry, "after", {});
        recording.objective = readJsonString(entry, "objective", {});
        recording.hint = readJsonString(entry, "hint", {});
        recording.keyId = readJsonString(entry, "key", {});
        recording.revealsNodes = readJsonBool(entry, "revealsNodes", false);
        if (const auto pages = entry.find("pages"); pages != entry.end() && pages->is_array()) {
            for (const auto& page : *pages) {
                if (page.is_object()) {
                    recording.pages.push_back({ readJsonString(page, "heading", {}),
                        readJsonString(page, "text", {}), readJsonString(page, "picture", {}) });
                }
            }
        }
        result.emplace(id, std::move(recording));
    }
    return result;
}

double RecordingPlayer::readingSeconds(const std::string& text)
{
    return static_cast<double>(letters(translated(text))) / kLettersPerSecond + kPageRest;
}

void RecordingPlayer::start(const Recording& recording)
{
    m_recording = recording;
    m_page = 0;
    m_elapsed = 0.0;
    m_clock = 0.0;
    m_spoken = false;
    m_stage = recording.pages.empty() ? Stage::After : Stage::Pages;
}

std::string RecordingPlayer::advance(double seconds)
{
    if (!active()) {
        return {};
    }
    m_clock += seconds;
    m_elapsed += seconds;
    const auto enter = [this](Stage stage) {
        m_stage = stage;
        m_elapsed = 0.0;
        m_spoken = false;
    };
    if (m_stage == Stage::Pages) {
        const auto& text = m_recording.pages[m_page].text;
        const bool last = m_page + 1 == m_recording.pages.size();
        // A broken page does not rest: it falls apart in the middle of a word.
        if (m_elapsed >= readingSeconds(text) - (last && m_recording.damaged() ? kPageRest : 0.0)) {
            if (last) {
                enter(m_recording.damaged() ? Stage::Breaking : Stage::After);
            }
            else {
                ++m_page;
                enter(Stage::Pages);
            }
        }
    }
    else if (m_stage == Stage::Breaking && m_elapsed >= kBreakingSeconds) {
        enter(Stage::After);
    }
    else if (m_stage == Stage::After && m_elapsed >= readingSeconds(m_recording.after)) {
        stop();
        return {};
    }
    if (m_spoken) {
        return {};
    }
    m_spoken = true;
    return m_stage == Stage::Pages ? m_recording.pages[m_page].text
        : m_stage == Stage::After ? m_recording.after : std::string();
}

void RecordingPlayer::paint(Texture& image, HologramTools& tools) const
{
    if (image.width() != kRecordingWidth || image.height() != kRecordingHeight) {
        image.resize(kRecordingWidth, kRecordingHeight);
    }
    std::fill_n(image.pixels(), std::size_t(kRecordingWidth) * kRecordingHeight, 0u);
    if (!showing()) {
        shine(image, m_clock, 0);
        return;
    }
    const auto& page = m_recording.pages[m_page];
    const bool breaking = m_stage == Stage::Breaking;
    const bool last = m_page + 1 == m_recording.pages.size();
    const auto reading = readingSeconds(page.text) - kPageRest;
    const auto read = breaking || reading <= 0 ? 1.0 : std::min(1.0, m_elapsed / reading);
    const auto* picture = page.picture.empty() ? nullptr : tools.picture(page.picture);

    tools.draw(image, [&](HudCanvas& canvas) {
        constexpr int margin = 24, right = kScreen - margin;
        for (const auto& [x, y, dx, dy] : { std::array{ 3, 3, 1, 1 }, { kScreen - 4, 3, -1, 1 },
                 { 3, kScreen - 4, 1, -1 }, { kScreen - 4, kScreen - 4, -1, -1 } }) {
            canvas.line({ { x + 44 * dx, y }, { x, y }, { x, y + 44 * dy } }, { kLight, 3 });
        }
        canvas.text(margin, 16, m_recording.title, kLight, HudFont::Title);
        canvas.text(margin, 54, m_recording.subtitle, kText, HudFont::Small);
        const auto count = std::to_string(m_page + 1) + "/" + std::to_string(m_recording.pages.size());
        canvas.text(right - canvas.textWidth(count, HudFont::Small), 54, count, kLight, HudFont::Small);
        canvas.fill({ margin, 78, right, 80 }, kDim);

        int y = 92;
        if (picture && !picture->empty()) {
            const auto height = std::min(200, int((right - margin) * double(picture->height()) / picture->width()));
            const auto width = int(height * double(picture->width()) / picture->height());
            const auto left = (kScreen - width) / 2;
            canvas.picture(*picture, { left, y, left + width, y + height });
            canvas.frame({ left - 1, y - 1, left + width + 1, y + height + 1 }, { kDim, 1 });
            y += height + 14;
        }
        if (!page.heading.empty()) {
            canvas.text(margin, y, page.heading, kHeading, HudFont::Large);
            y += 34;
        }
        auto left = static_cast<std::size_t>(read * static_cast<double>(letters(translated(page.text))) + 0.5);
        for (const auto& line : wrapText(canvas, page.text, right - margin, HudFont::Large)) {
            if (y > kScreen - 64) break;
            const auto shown = firstLetters(line, left);
            canvas.text(margin, y, shown, kText, HudFont::Large);
            if (left <= letters(line)) {
                if (std::fmod(m_clock, 0.6) < 0.36) {
                    const auto x = margin + canvas.textWidth(shown, HudFont::Large) + 3;
                    canvas.fill({ x, y + 3, x + 10, y + 22 }, kLight);
                }
                break;
            }
            left -= std::min(left, letters(line) + 1); // The space where the line breaks.
            y += 27;
        }

        // How much of the file has been read.
        const auto done = (static_cast<double>(m_page) + read) / static_cast<double>(m_recording.pages.size()) * m_recording.readable;
        const HudRect bar{ margin, kScreen - 26, right - 70, kScreen - 18 };
        canvas.frame(bar, { breaking ? kAlarm : kDim, 1 });
        canvas.fill({ bar.left, bar.top, bar.left + int(bar.width() * done), bar.bottom }, breaking ? kAlarm : kLight);
        const auto percent = std::to_string(int(std::lround(done * 100))) + "%";
        canvas.text(right - canvas.textWidth(percent, HudFont::Small), kScreen - 32, percent, breaking ? kAlarm : kLight, HudFont::Small);

        if (breaking && std::fmod(m_elapsed, 0.7) < 0.5) {
            const HudRect box{ 74, 214, kScreen - 74, 300 };
            canvas.fill(box, hudRgb(52, 6, 4));
            canvas.frame(box, { kAlarm, 3 });
            const std::string title = "FILE DAMAGED", note = "The rest of the file cannot be read.";
            canvas.text((kScreen - canvas.textWidth(title, HudFont::Title)) / 2, box.top + 12, title, hudRgb(255, 190, 180), HudFont::Title);
            canvas.text((kScreen - canvas.textWidth(note, HudFont::Small)) / 2, box.top + 54, note, hudRgb(255, 190, 180), HudFont::Small);
        }
    });

    // The damage announces itself while the last page is read.
    const auto damage = !m_recording.damaged() ? 0.0 : breaking ? std::min(1.0, 0.75 + m_elapsed / kBreakingSeconds * 0.4)
        : last ? std::max(0.0, read - 0.45) * 1.1 : std::fmod(m_clock, 5.0) < 0.12 ? 0.3 : 0.0;
    shine(image, m_clock, damage);
}
