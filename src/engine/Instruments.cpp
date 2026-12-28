// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Instruments.h"

#include "JsonFields.h"
#include "Texture.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace {

using Rect = InstrumentPanel::Rect;

constexpr std::array<std::string_view, InstrumentReadings::SignalCount> kSignalNames{
    "time", "altitude", "speed", "heading", "climb", "pitch", "power", "progress", "distance", "ramp"
};
constexpr double kDarkLamp = 0.10; // A lamp that is off still shows a trace of its color.
constexpr std::size_t kValuesPerLayer = 5;

bool readNumbers(const nlohmann::json& node, const char* name, std::size_t count, double* values)
{
    const auto field = node.find(name);
    if (field == node.end() || !field->is_array() || field->size() != count) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto& value = (*field)[i];
        if (!value.is_number() || !(std::abs(value.get<double>()) <= 65536.0)) {
            return false;
        }
        values[i] = value.get<double>();
    }
    return true;
}

std::optional<Rect> readRect(const nlohmann::json& node, const char* name)
{
    std::array<double, 4> values{};
    if (!readNumbers(node, name, values.size(), values.data())
        || values[0] < 0.0 || values[1] < 0.0 || values[2] < 1.0 || values[3] < 1.0) {
        return std::nullopt;
    }
    return Rect{ static_cast<int>(values[0]), static_cast<int>(values[1]),
        static_cast<int>(values[2]), static_cast<int>(values[3]) };
}

bool contains(const Texture& image, const Rect& rect) noexcept
{
    return rect.x >= 0 && rect.y >= 0
        && static_cast<std::int64_t>(rect.x) + rect.width <= image.width()
        && static_cast<std::int64_t>(rect.y) + rect.height <= image.height();
}

Rect common(const Rect& a, const Rect& b) noexcept
{
    const auto x = std::max(a.x, b.x);
    const auto y = std::max(a.y, b.y);
    return { x, y, std::max(0, std::min(a.x + a.width, b.x + b.width) - x),
        std::max(0, std::min(a.y + a.height, b.y + b.height) - y) };
}

// Premultiplied, from 0 to 255 and from 0 to 1.
struct Sample {
    std::array<float, 3> color{};
    float opacity = 0.0f;
};

Sample samplePiece(const Texture& image, const Rect& piece, bool tiles, int u, int v, bool transparent) noexcept
{
    if (tiles) {
        u %= piece.width;
        u += u < 0 ? piece.width : 0;
    }
    if (u < 0 || v < 0 || u >= piece.width || v >= piece.height) {
        return {};
    }
    const auto pixel = image.pixels()[static_cast<std::size_t>(piece.y + v) * image.width() + piece.x + u];
    const auto opacity = transparent ? static_cast<float>(pixel >> 24) / 255.0f : 1.0f;
    return { { static_cast<float>(pixel & 0xff) * opacity, static_cast<float>(pixel >> 8 & 0xff) * opacity,
        static_cast<float>(pixel >> 16 & 0xff) * opacity }, opacity };
}

Texture::Pixel mix(Texture::Pixel under, const Sample& over, float strength) noexcept
{
    const auto keep = 1.0f - over.opacity * strength;
    Texture::Pixel result = 0xff000000u;
    for (int channel = 0; channel < 3; ++channel) {
        const auto below = static_cast<float>(under >> (8 * channel) & 0xff);
        const auto value = std::clamp(below * keep + over.color[static_cast<std::size_t>(channel)] * strength, 0.0f, 255.0f);
        result |= static_cast<Texture::Pixel>(value + 0.5f) << (8 * channel);
    }
    return result;
}

double rounded(double value, double step) noexcept
{
    return std::round(value / step) * step;
}

} // namespace

double InstrumentPanel::Motion::at(const InstrumentReadings& readings) const noexcept
{
    auto value = (magnitude ? std::abs(readings[signal]) : readings[signal]) * scale + offset;
    if (wrap > 0.0) {
        value -= std::floor(value / wrap) * wrap;
    }
    if (sway != 0.0) {
        const auto angle = readings[InstrumentReadings::Time] / swaySeconds * 2.0 * std::numbers::pi;
        value += sway * (0.6 * std::sin(angle) + 0.4 * std::sin(angle * 2.7 + 1.3));
    }
    if (lowest) {
        value = std::max(value, *lowest);
    }
    if (highest) {
        value = std::min(value, *highest);
    }
    return value;
}

double InstrumentPanel::Blink::at(double time) const noexcept
{
    if (seconds <= 0.0) {
        return 1.0;
    }
    auto moment = time / seconds + phase;
    moment -= std::floor(moment);
    if (fades) {
        return std::max(0.0, 1.0 - moment / lit);
    }
    return moment < lit ? 1.0 : 0.0;
}

std::optional<InstrumentPanel::Motion> InstrumentPanel::readMotion(const nlohmann::json& node)
{
    if (node.is_number()) {
        return Motion{ .offset = node.get<double>() };
    }
    if (!node.is_object()) {
        return std::nullopt;
    }
    const auto name = readJsonString(node, "signal", "time");
    const auto signal = std::find(kSignalNames.begin(), kSignalNames.end(), name);
    if (signal == kSignalNames.end()) {
        return std::nullopt;
    }
    Motion result{ .signal = static_cast<InstrumentReadings::Signal>(signal - kSignalNames.begin()),
        .scale = readJsonDouble(node, "scale", 0.0), .offset = readJsonDouble(node, "offset", 0.0),
        .magnitude = readJsonBool(node, "magnitude", false), .wrap = readJsonDouble(node, "wrap", 0.0), .sway = readJsonDouble(node, "sway", 0.0),
        .swaySeconds = readJsonDouble(node, "swaySeconds", 1.0) };
    if (node.contains("min")) {
        result.lowest = readJsonDouble(node, "min", 0.0);
    }
    if (node.contains("max")) {
        result.highest = readJsonDouble(node, "max", 0.0);
    }
    return result.wrap >= 0.0 && result.swaySeconds > 0.0 ? std::optional(result) : std::nullopt;
}

std::optional<InstrumentPanel::Blink> InstrumentPanel::readBlink(const nlohmann::json& node)
{
    if (!node.is_object()) {
        return std::nullopt;
    }
    const Blink result{ readJsonDouble(node, "seconds", 0.0), readJsonDouble(node, "lit", 0.5),
        readJsonDouble(node, "phase", 0.0), readJsonBool(node, "fades", false) };
    return result.seconds > 0.0 && result.lit > 0.0 && result.lit <= 1.0 ? std::optional(result) : std::nullopt;
}

std::optional<InstrumentPanel::Layer> InstrumentPanel::readLayer(const nlohmann::json& node, const Rect& window)
{
    const auto source = node.is_object() ? readRect(node, "source") : std::nullopt;
    if (!source) {
        return std::nullopt;
    }
    Layer result{ .source = *source, .fromGlow = readJsonBool(node, "fromGlow", false),
        .tiles = readJsonBool(node, "tiles", false),
        .at = { static_cast<double>(window.x), static_cast<double>(window.y) } };
    if ((node.contains("at") && !readNumbers(node, "at", 2, result.at.data()))
        || (node.contains("pivot") && !readNumbers(node, "pivot", 2, result.pivot.data()))) {
        return std::nullopt;
    }
    for (const auto& [name, motion] : { std::pair{ "x", &result.x }, { "y", &result.y }, { "turn", &result.turn } }) {
        if (const auto field = node.find(name); field != node.end()) {
            const auto parsed = readMotion(*field);
            if (!parsed) {
                return std::nullopt;
            }
            *motion = *parsed;
        }
    }
    if (const auto field = node.find("frame"); field != node.end()) {
        std::array<double, 2> step{};
        result.frame = readMotion(*field);
        result.frames = readJsonInt(node, "frames", 0);
        if (!result.frame || result.frames < 1 || result.frames > 4096 || !readNumbers(node, "frameStep", 2, step.data())) {
            return std::nullopt;
        }
        result.frameStep = { static_cast<int>(step[0]), static_cast<int>(step[1]) };
    }
    if (node.contains("clip") && !(result.clip = readRect(node, "clip"))) {
        return std::nullopt;
    }
    if (const auto field = node.find("blink"); field != node.end()) {
        const auto blink = readBlink(*field);
        if (!blink) {
            return std::nullopt;
        }
        result.blink = *blink;
    }
    return result;
}

std::optional<InstrumentPanel> InstrumentPanel::read(const nlohmann::json& node)
{
    const auto displays = node.is_object() ? node.find("displays") : node.end();
    if (!node.is_object() || displays == node.end() || !displays->is_array() || displays->empty()) {
        return std::nullopt;
    }
    InstrumentPanel result;
    for (const auto& entry : *displays) {
        const auto window = entry.is_object() ? readRect(entry, "window") : std::nullopt;
        if (!window) {
            return std::nullopt;
        }
        Display display{ .window = *window };
        if (const auto field = entry.find("blink"); field != entry.end()) {
            const auto blink = readBlink(*field);
            if (!blink) {
                return std::nullopt;
            }
            display.blink = *blink;
        }
        if (const auto layers = entry.find("layers"); layers != entry.end()) {
            if (!layers->is_array()) {
                return std::nullopt;
            }
            for (const auto& layer : *layers) {
                auto parsed = readLayer(layer, *window);
                if (!parsed) {
                    return std::nullopt;
                }
                display.layers.push_back(std::move(*parsed));
            }
        }
        result.m_displays.push_back(std::move(display));
    }
    return result;
}

bool InstrumentPanel::fits(const Texture& glow, const Texture& parts) const noexcept
{
    return std::all_of(m_displays.begin(), m_displays.end(), [&](const Display& display) {
        return contains(glow, display.window)
            && std::all_of(display.layers.begin(), display.layers.end(), [&](const Layer& layer) {
                const auto& image = layer.fromGlow ? glow : parts;
                auto last = layer.source;
                last.x += layer.frameStep[0] * (layer.frames - 1);
                last.y += layer.frameStep[1] * (layer.frames - 1);
                return contains(image, layer.source) && contains(image, last);
            });
    });
}

std::vector<InstrumentPanel::Rect> InstrumentPanel::draw(const InstrumentReadings& readings, const Texture& glow,
    const Texture& parts, Texture& canvas, std::vector<Look>& looks) const
{
    std::vector<Rect> changed;
    const auto time = readings[InstrumentReadings::Time];
    const bool everything = looks.size() != m_displays.size();
    looks.resize(m_displays.size());
    for (std::size_t index = 0; index < m_displays.size(); ++index) {
        const auto& display = m_displays[index];
        const auto lamp = std::lerp(kDarkLamp, 1.0, display.blink.at(time));
        Look look{ rounded(lamp, 1.0 / 32.0) };
        look.reserve(1 + display.layers.size() * kValuesPerLayer);
        for (const auto& layer : display.layers) {
            look.push_back(rounded(layer.x.at(readings), 0.125));
            look.push_back(rounded(layer.y.at(readings), 0.125));
            look.push_back(rounded(layer.turn.at(readings), 0.125));
            look.push_back(layer.frame
                ? std::clamp(std::floor(layer.frame->at(readings)), 0.0, static_cast<double>(layer.frames - 1)) : 0.0);
            look.push_back(rounded(layer.blink.at(time), 1.0 / 32.0));
        }
        if (!everything && look == looks[index]) {
            continue;
        }
        const auto& window = display.window;
        for (int y = window.y; y < window.y + window.height; ++y) {
            const auto* row = glow.pixels() + static_cast<std::size_t>(y) * glow.width() + window.x;
            std::copy(row, row + window.width, canvas.pixels() + static_cast<std::size_t>(y) * canvas.width() + window.x);
        }
        for (std::size_t i = 0; i < display.layers.size(); ++i) {
            const auto& layer = display.layers[i];
            const auto* state = look.data() + 1 + i * kValuesPerLayer;
            const auto strength = static_cast<float>(state[4]);
            if (strength <= 0.0f) {
                continue;
            }
            const auto& image = layer.fromGlow ? glow : parts;
            auto piece = layer.source;
            piece.x += static_cast<int>(state[3]) * layer.frameStep[0];
            piece.y += static_cast<int>(state[3]) * layer.frameStep[1];
            const auto angle = state[2] * std::numbers::pi / 180.0;
            const auto cosine = std::cos(angle);
            const auto sine = std::sin(angle);
            const auto originX = layer.at[0] + state[0];
            const auto originY = layer.at[1] + state[1];
            auto area = layer.clip ? common(window, *layer.clip) : window;
            if (!layer.tiles) {
                // Only the pixels that the turned piece can reach.
                double left = 1e9, top = 1e9, right = -1e9, bottom = -1e9;
                for (int corner = 0; corner < 4; ++corner) {
                    const auto u = (corner & 1 ? piece.width : 0) - layer.pivot[0];
                    const auto v = (corner & 2 ? piece.height : 0) - layer.pivot[1];
                    const auto x = originX + u * cosine - v * sine;
                    const auto y = originY + u * sine + v * cosine;
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
                const auto bounded = [](double value) { return static_cast<int>(std::clamp(value, -1e6, 1e6)); };
                const auto x = bounded(std::floor(left)), y = bounded(std::floor(top));
                area = common(area, { x, y, bounded(std::ceil(right)) - x, bounded(std::ceil(bottom)) - y });
            }
            const bool aligned = state[2] == 0.0
                && originX - layer.pivot[0] == std::floor(originX - layer.pivot[0])
                && originY - layer.pivot[1] == std::floor(originY - layer.pivot[1]);
            const bool transparent = !layer.fromGlow && parts.hasAlpha();
            for (int y = area.y; y < area.y + area.height; ++y) {
                auto* row = canvas.pixels() + static_cast<std::size_t>(y) * canvas.width();
                for (int x = area.x; x < area.x + area.width; ++x) {
                    const auto dx = x + 0.5 - originX;
                    const auto dy = y + 0.5 - originY;
                    const auto u = dx * cosine + dy * sine + layer.pivot[0] - 0.5;
                    const auto v = dy * cosine - dx * sine + layer.pivot[1] - 0.5;
                    Sample sample;
                    if (aligned) {
                        sample = samplePiece(image, piece, layer.tiles, static_cast<int>(std::lround(u)), static_cast<int>(std::lround(v)), transparent);
                    } else {
                        const auto left = std::floor(u);
                        const auto top = std::floor(v);
                        const auto across = static_cast<float>(u - left);
                        const auto down = static_cast<float>(v - top);
                        for (int corner = 0; corner < 4; ++corner) {
                            const auto weight = (corner & 1 ? across : 1.0f - across) * (corner & 2 ? down : 1.0f - down);
                            const auto part = samplePiece(image, piece, layer.tiles, static_cast<int>(left) + (corner & 1),
                                static_cast<int>(top) + (corner >> 1), transparent);
                            for (std::size_t channel = 0; channel < 3; ++channel) {
                                sample.color[channel] += part.color[channel] * weight;
                            }
                            sample.opacity += part.opacity * weight;
                        }
                    }
                    if (sample.opacity > 0.0f) {
                        row[x] = mix(row[x], sample, strength);
                    }
                }
            }
        }
        if (look.front() < 1.0) {
            for (int y = window.y; y < window.y + window.height; ++y) {
                auto* row = canvas.pixels() + static_cast<std::size_t>(y) * canvas.width();
                for (int x = window.x; x < window.x + window.width; ++x) {
                    row[x] = mix(0, { { static_cast<float>(row[x] & 0xff), static_cast<float>(row[x] >> 8 & 0xff),
                        static_cast<float>(row[x] >> 16 & 0xff) }, 1.0f }, static_cast<float>(look.front()));
                }
            }
        }
        looks[index] = std::move(look);
        changed.push_back(window);
    }
    return changed;
}
