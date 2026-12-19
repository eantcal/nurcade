// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "PlayerCapture.h"

#include "FrameBuffer.h"
#include "GifWriter.h"
#include "Texture.h"
#include "TextureLoader.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;

class PlayerCaptureTests : public ::testing::Test {
protected:
    PlayerCaptureTests()
    {
        fs::remove_all(folder);
        for (std::uint32_t i = 0; i < frame.width() * frame.height(); ++i) {
            frame.pixels()[i] = 0x202830u + i % 64;
        }
    }
    ~PlayerCaptureTests() override { fs::remove_all(folder); }

    void show(PlayerCapture& capture) const
    {
        capture.submit(frame, static_cast<int>(frame.width()), static_cast<int>(frame.height()));
    }

    // The only file there.
    std::string saved(const std::string& extension) const
    {
        std::string content;
        int count = 0;
        for (const auto& file : fs::directory_iterator(folder)) {
            EXPECT_EQ(extension, file.path().extension().string());
            std::ifstream input(file.path(), std::ios::binary);
            content.assign(std::istreambuf_iterator<char>(input), {});
            ++count;
        }
        EXPECT_EQ(1, count);
        return content;
    }

    const fs::path folder = fs::temp_directory_path()
        / ("nurcade-capture-" + std::to_string(GetCurrentProcessId()));
    FrameBuffer frame{ 800, 400 };
};

TEST_F(PlayerCaptureTests, SavesOnePhotoAtFullSize)
{
    PlayerCapture capture(folder);
    show(capture);
    capture.photo();
    show(capture);
    show(capture);
    capture.finish();
    const auto png = saved(".png");
    ASSERT_GT(png.size(), 24u);
    EXPECT_EQ("PNG", png.substr(1, 3));
    EXPECT_EQ(std::string("\0\0\x03\x20\0\0\x01\x90", 8), png.substr(16, 8));
}

TEST_F(PlayerCaptureTests, SavesALoopingRecordingWhenTheGameEnds)
{
    PlayerCapture capture(folder);
    capture.toggle();
    for (int i = 0; i < 3; ++i) {
        show(capture);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
    }
    capture.finish();
    const auto gif = saved(".gif");
    ASSERT_GT(gif.size(), 10u);
    EXPECT_EQ("GIF89a", gif.substr(0, 6));
    EXPECT_EQ(std::string("\x80\x02\x40\x01", 4), gif.substr(6, 4)) << "640 x 320";
    EXPECT_NE(std::string::npos, gif.find("NETSCAPE2.0"));
}

// Windows must read back every pixel, whatever the number of codes.
TEST_F(PlayerCaptureTests, WritesRecordingsThatOtherProgramsCanRead)
{
    fs::create_directories(folder);
    const auto file = (folder / "noise.gif").string();
    GifWriter::Palette palette;
    for (std::uint32_t i = 0; i < 256; ++i) {
        palette[i] = i << 16 | (255 - i) << 8 | (i * 7 & 0xff);
    }
    std::uint32_t seed = 1;
    // Around the lengths where the codes of random pixels get longer or start again.
    std::vector<int> widths{ 1, 2, 60'000 };
    for (const int change : { 256, 768, 1792, 3840 }) {
        for (int width = change - 8; width <= change + 8; ++width) {
            widths.push_back(width);
        }
    }
    for (const int colors : { 1, 3, 256 }) {
        for (const int width : widths) {
            constexpr int height = 1;
            std::vector<std::uint8_t> pixels(width * height);
            for (auto& pixel : pixels) {
                seed = seed * 1664525 + 1013904223;
                pixel = static_cast<std::uint8_t>((seed >> 16) % colors);
            }
            {
                std::ofstream output(file, std::ios::binary);
                GifWriter gif(output, width, height);
                gif.frame(pixels, palette, 10);
                gif.finish();
                ASSERT_TRUE(output);
            }
            const auto image = loadTextureFromFile(file, 0, 0);
            ASSERT_TRUE(image);
            ASSERT_EQ(width, static_cast<int>(image->width()));
            ASSERT_EQ(height, static_cast<int>(image->height()));
            int wrong = 0;
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                wrong += (image->pixels()[i] & 0xffffff) != palette[pixels[i]];
            }
            EXPECT_EQ(0, wrong) << colors << " colors, " << width << " pixels";
        }
    }
}

TEST_F(PlayerCaptureTests, StopsRecordingWhenItCannotSave)
{
    std::ofstream(folder) << "A file where the folder should be.";
    PlayerCapture capture(folder);
    capture.toggle();
    for (int i = 0; i < 100 && capture.recording(); ++i) {
        show(capture);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    EXPECT_FALSE(capture.recording());

    fs::remove(folder);
    capture.toggle();
    show(capture);
    EXPECT_TRUE(capture.recording()) << "The next one starts afresh.";
    capture.finish();
    EXPECT_EQ("GIF89a", saved(".gif").substr(0, 6));
}

} // namespace
