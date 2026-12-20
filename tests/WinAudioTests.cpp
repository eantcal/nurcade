#include "SoundFile.h"

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

// 100 stereo samples at 22050 Hz.
std::string writeWave()
{
    const auto file = (std::filesystem::temp_directory_path() / "nurcade_audio_test.wav").string();
    const auto put = [out = std::make_shared<std::ofstream>(file, std::ios::binary)](auto value) {
        out->write(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    const auto tag = [&put](const char (&text)[5]) {
        for (int i = 0; i < 4; ++i) {
            put(text[i]);
        }
    };
    tag("RIFF"); put(std::uint32_t{ 36 + 400 }); tag("WAVE");
    tag("fmt "); put(std::uint32_t{ 16 }); put(std::uint16_t{ 1 }); put(std::uint16_t{ 2 });
    put(std::uint32_t{ 22050 }); put(std::uint32_t{ 88200 }); put(std::uint16_t{ 4 }); put(std::uint16_t{ 16 });
    tag("data"); put(std::uint32_t{ 400 });
    for (short sample = 0; sample < 200; ++sample) {
        put(sample);
    }
    return file;
}

} // namespace

TEST(SoundFileTests, DecodesAFileOnceAndKeepsIt)
{
    const auto file = writeWave();
    std::string error;
    const auto sound = loadSoundFile(file, &error);
    ASSERT_TRUE(sound) << error;
    EXPECT_EQ(sound->channels, 2);
    EXPECT_EQ(sound->sampleRate, 22050);
    EXPECT_EQ(sound->bitsPerSample, 16);
    ASSERT_EQ(sound->bytes.size(), 400u);
    short last = 0;
    std::memcpy(&last, sound->bytes.data() + 398, sizeof(last));
    EXPECT_EQ(last, 199);
    std::filesystem::remove(file);
    EXPECT_EQ(loadSoundFile(file), sound);
}

TEST(SoundFileTests, AMissingFileIsAnError)
{
    std::string error;
    EXPECT_FALSE(loadSoundFile("missing.ogg", &error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(isSampledSoundFile("song.MID"));
    EXPECT_TRUE(isSampledSoundFile("song.ogg"));
}
