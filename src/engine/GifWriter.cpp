// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "GifWriter.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {

constexpr int kClear = 256;
constexpr int kEnd = 257;
constexpr int kFirstCode = 258;
constexpr int kCodes = 4096;

// Packs codes of variable length into bytes.
class CodeStream {
public:
    void add(int code, int bits)
    {
        m_pending |= static_cast<std::uint32_t>(code) << m_count;
        for (m_count += bits; m_count >= 8; m_count -= 8) {
            m_bytes.push_back(static_cast<char>(m_pending & 0xff));
            m_pending >>= 8;
        }
    }

    const std::string& finish()
    {
        if (m_count > 0) {
            m_bytes.push_back(static_cast<char>(m_pending & 0xff));
        }
        return m_bytes;
    }

private:
    std::string m_bytes;
    std::uint32_t m_pending = 0;
    int m_count = 0;
};

std::string compress(std::span<const std::uint8_t> pixels)
{
    CodeStream stream;
    // The code for every known sequence followed by every byte. Zero means unknown.
    std::vector<std::uint16_t> next(kCodes * 256);
    int size = 9;
    int free = kFirstCode;
    stream.add(kClear, size);
    int sequence = pixels.front();
    for (const auto pixel : pixels.subspan(1)) {
        auto& longer = next[static_cast<std::size_t>(sequence) * 256 + pixel];
        if (longer) {
            sequence = longer;
            continue;
        }
        stream.add(sequence, size);
        if (free < kCodes) {
            longer = static_cast<std::uint16_t>(free);
            // The reader learns each code one step later.
            if (free++ == 1 << size) {
                ++size;
            }
        }
        else {
            stream.add(kClear, size);
            std::fill(next.begin(), next.end(), std::uint16_t{ 0 });
            size = 9;
            free = kFirstCode;
        }
        sequence = pixel;
    }
    stream.add(sequence, size);
    // The reader learns one more code from the last sequence.
    if (free == 1 << size && size < 12) {
        ++size;
    }
    stream.add(kEnd, size);
    return stream.finish();
}

} // namespace

GifWriter::GifWriter(std::ostream& output, int width, int height)
    : m_output(output)
    , m_width(width)
    , m_height(height)
{
    m_output << "GIF89a";
    word(width);
    word(height);
    m_output.write("\x70\0\0", 3); // No common palette.
    m_output.write("\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0", 19); // Repeat forever.
}

void GifWriter::word(int value)
{
    m_output.put(static_cast<char>(value & 0xff)).put(static_cast<char>(value >> 8 & 0xff));
}

void GifWriter::frame(std::span<const std::uint8_t> pixels, const Palette& palette, int delay)
{
    m_output.write("\x21\xf9\x04\x04", 4);
    word(delay);
    m_output.write("\0\0\x2c", 3);
    word(0);
    word(0);
    word(m_width);
    word(m_height);
    m_output.put('\x87'); // 256 colors of its own.
    for (const auto color : palette) {
        m_output.put(static_cast<char>(color >> 16 & 0xff))
            .put(static_cast<char>(color >> 8 & 0xff)).put(static_cast<char>(color & 0xff));
    }
    m_output.put('\x08');
    const auto data = compress(pixels);
    for (std::size_t start = 0; start < data.size(); start += 255) {
        const auto length = std::min<std::size_t>(255, data.size() - start);
        m_output.put(static_cast<char>(length));
        m_output.write(data.data() + start, static_cast<std::streamsize>(length));
    }
    m_output.put('\0');
}

void GifWriter::finish()
{
    m_output.put('\x3b');
    m_output.flush();
}
