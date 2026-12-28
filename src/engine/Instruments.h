// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "MapCell.h"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

class Texture;

// What the instruments of a vehicle measure now.
struct InstrumentReadings {
    enum Signal : std::size_t {
        Time, // Seconds.
        Altitude, // Metres above the landing place.
        Speed, // Kilometres per hour.
        Heading, // Degrees clockwise from north.
        Climb, // Metres per second.
        Pitch, // Degrees. Positive when the nose points up.
        Power, // From 0 to 1.
        Progress, // Share of the journey already behind, from 0 to 1.
        Distance, // Metres travelled.
        Ramp, // 0 when closed, 1 when open.
        SignalCount
    };

    std::array<double, SignalCount> values{ 0, 0, 0, 0, 0, 0, 0.1, 1, 0, 1 }; // Landed, with the ramp open.

    double& operator[](Signal signal) noexcept { return values[signal]; }
    double operator[](Signal signal) const noexcept { return values[signal]; }
};

// Displays, gauges and lights painted over the image that makes a model glow. Each display is a window of
// that image. Pieces of a second image, the parts, move inside it with the readings.
class InstrumentPanel {
public:
    struct Rect {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;

        bool operator==(const Rect&) const = default;
    };

    // Returns nothing when the description is not valid. The caller resolves the image of the parts.
    static std::optional<InstrumentPanel> read(const nlohmann::json& node);

    MapCell::TextureKey partsTexture = 0;

    // Whether every rectangle lies inside its image.
    bool fits(const Texture& glow, const Texture& parts) const noexcept;

    // What a display shows. Equal looks need no new drawing.
    using Look = std::vector<double>;

    // Draws the displays that changed on the canvas, which starts as a copy of the glow image, and returns
    // their windows. An empty list of looks draws everything.
    std::vector<Rect> draw(const InstrumentReadings& readings, const Texture& glow, const Texture& parts,
        Texture& canvas, std::vector<Look>& looks) const;

private:
    // A number that follows a reading: value * scale + offset, then the limits, the wrap and the sway.
    struct Motion {
        InstrumentReadings::Signal signal = InstrumentReadings::Time;
        double scale = 0.0;
        double offset = 0.0;
        std::optional<double> lowest;
        std::optional<double> highest;
        bool magnitude = false; // Drops the sign of the reading.
        double wrap = 0.0; // Starts again from zero after this value.
        double sway = 0.0; // Added as a slow, uneven wave.
        double swaySeconds = 1.0;

        double at(const InstrumentReadings& readings) const noexcept;
    };

    // Lamps go dark in turns.
    struct Blink {
        double seconds = 0.0; // Zero never blinks.
        double lit = 0.5; // Share of the time.
        double phase = 0.0;
        bool fades = false; // Goes dark slowly after each flash.

        double at(double time) const noexcept;
    };

    struct Layer {
        Rect source;
        bool fromGlow = false; // Takes the piece from the glow image instead of the parts.
        bool tiles = false; // The piece repeats side by side.
        std::array<double, 2> at{}; // Where the pivot goes, in the glow image.
        std::array<double, 2> pivot{}; // In the piece.
        Motion x;
        Motion y;
        Motion turn; // Degrees clockwise.
        std::optional<Motion> frame; // Which one of several pieces. The next one is a step away.
        int frames = 1;
        std::array<int, 2> frameStep{};
        std::optional<Rect> clip; // Inside the window.
        Blink blink;
    };

    struct Display {
        Rect window;
        std::vector<Layer> layers;
        Blink blink; // Of the whole window.
    };

    static std::optional<Motion> readMotion(const nlohmann::json& node);
    static std::optional<Blink> readBlink(const nlohmann::json& node);
    static std::optional<Layer> readLayer(const nlohmann::json& node, const Rect& window);

    std::vector<Display> m_displays;
};
