// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <array>
#include <cstdint>
#include <ostream>
#include <span>

// Writes an animation that repeats forever. Check the stream for errors.
class GifWriter {
public:
    using Palette = std::array<std::uint32_t, 256>; // 0xRRGGBB

    GifWriter(std::ostream& output, int width, int height); // At most 65535 each.

    // One palette index for every pixel, from the top left. The delay is in hundredths of a second.
    void frame(std::span<const std::uint8_t> pixels, const Palette& palette, int delay);
    void finish();

private:
    void word(int value);

    std::ostream& m_output;
    int m_width;
    int m_height;
};
