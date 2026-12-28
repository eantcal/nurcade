#include "Instruments.h"
#include "Texture.h"
#include "WorldJsonLoader.h"
#include "WorldMap.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>

namespace {

constexpr Texture::Pixel kDark = 0xff000000u;
constexpr Texture::Pixel kRed = 0xff0000ffu;
constexpr Texture::Pixel kGreen = 0xff00ff00u;
constexpr Texture::Pixel kBlue = 0xffff0000u;

// A panel of 16 by 8 pixels. The parts are a red, a green and a blue square of 4 pixels, then nothing.
class InstrumentsTests : public ::testing::Test {
protected:
    InstrumentsTests()
    {
        std::fill_n(glow.pixels(), 16 * 8, kDark);
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 16; ++x) {
                parts.setPixel(x, y, x < 4 ? kRed : x < 8 ? kGreen : x < 12 ? kBlue : 0u);
            }
        }
        parts.setHasAlpha(true);
        canvas = glow;
    }

    std::size_t draw(const char* displays)
    {
        const auto panel = InstrumentPanel::read(nlohmann::json{ { "displays", nlohmann::json::parse(displays) } });
        if (!panel || !panel->fits(glow, parts)) {
            ADD_FAILURE() << displays;
            return 0;
        }
        return panel->draw(readings, glow, parts, canvas, looks).size();
    }

    Texture glow{ 16, 8 };
    Texture parts{ 16, 4 };
    Texture canvas;
    InstrumentReadings readings;
    std::vector<InstrumentPanel::Look> looks;
};

TEST_F(InstrumentsTests, APieceFollowsAReadingInsideItsWindow)
{
    const auto needle = R"([ { "window": [0, 0, 8, 8], "layers": [
        { "source": [0, 0, 4, 4], "at": [0, 2], "x": { "signal": "speed", "scale": 0.1, "max": 6 } } ] } ])";
    readings[InstrumentReadings::Speed] = 0;
    EXPECT_EQ(draw(needle), 1u);
    EXPECT_EQ(canvas.getPixel(0, 2), kRed);
    EXPECT_EQ(canvas.getPixel(4, 2), kDark);
    EXPECT_EQ(canvas.getPixel(0, 1), kDark);

    EXPECT_EQ(draw(needle), 0u); // Nothing moved.

    readings[InstrumentReadings::Speed] = 20;
    EXPECT_EQ(draw(needle), 1u);
    EXPECT_EQ(canvas.getPixel(1, 2), kDark); // The old place is clean.
    EXPECT_EQ(canvas.getPixel(5, 2), kRed);

    readings[InstrumentReadings::Speed] = 900;
    draw(needle);
    EXPECT_EQ(canvas.getPixel(7, 2), kRed);
    EXPECT_EQ(canvas.getPixel(8, 2), kDark); // Never outside the window.
}

TEST_F(InstrumentsTests, FramesTilesAndTurnsChooseThePixels)
{
    const auto digit = R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4],
        "frame": { "signal": "altitude", "wrap": 3 }, "frames": 3, "frameStep": [4, 0] } ] } ])";
    draw(digit); // A scale of zero stays on the first one.
    EXPECT_EQ(canvas.getPixel(1, 1), kRed);
    const auto counting = R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4],
        "frame": { "signal": "altitude", "scale": 1, "wrap": 3 }, "frames": 3, "frameStep": [4, 0] } ] } ])";
    for (const auto& [altitude, color] : { std::pair{ 1.9, kGreen }, { 2.0, kBlue }, { 4.5, kGreen } }) {
        readings[InstrumentReadings::Altitude] = altitude;
        draw(counting);
        EXPECT_EQ(canvas.getPixel(1, 1), color) << altitude;
    }

    looks.clear();
    draw(R"([ { "window": [0, 0, 16, 8], "layers": [
        { "source": [0, 0, 8, 4], "tiles": true, "x": -4, "clip": [0, 0, 16, 2] } ] } ])");
    EXPECT_EQ(canvas.getPixel(1, 0), kGreen);
    EXPECT_EQ(canvas.getPixel(5, 0), kRed);
    EXPECT_EQ(canvas.getPixel(13, 1), kRed);
    EXPECT_EQ(canvas.getPixel(13, 2), kDark);

    looks.clear();
    draw(R"([ { "window": [0, 0, 16, 8], "layers": [
        { "source": [0, 0, 8, 4], "at": [8, 4], "pivot": [0, 0], "turn": 180 } ] } ])");
    EXPECT_EQ(canvas.getPixel(6, 2), kRed);
    EXPECT_EQ(canvas.getPixel(2, 2), kGreen);
    EXPECT_EQ(canvas.getPixel(9, 5), kDark);
}

TEST_F(InstrumentsTests, LampsBlinkAndTheirWindowsAloneAreDrawnAgain)
{
    std::fill_n(glow.pixels(), 16 * 8, kGreen);
    canvas = glow;
    const auto lamps = R"([ { "window": [0, 0, 4, 4], "blink": { "seconds": 2, "lit": 0.5 } }, { "window": [8, 0, 4, 4] } ])";
    readings[InstrumentReadings::Time] = 0.2;
    EXPECT_EQ(draw(lamps), 2u);
    EXPECT_EQ(canvas.getPixel(1, 1), kGreen);
    readings[InstrumentReadings::Time] = 1.2;
    EXPECT_EQ(draw(lamps), 1u);
    EXPECT_LT(canvas.getPixel(1, 1) >> 8 & 0xff, 40u);
    EXPECT_EQ(canvas.getPixel(9, 1), kGreen);
    readings[InstrumentReadings::Time] = 2.2;
    EXPECT_EQ(draw(lamps), 1u);
    EXPECT_EQ(canvas.getPixel(1, 1), kGreen);
}

TEST_F(InstrumentsTests, RefusesInvalidDescriptions)
{
    for (const auto* text : { "[]", "3", R"([ { } ])", R"([ { "window": [0, 0, 0, 4] } ])", R"([ { "window": [0, 0, 4] } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { } ] } ])",
             R"([ { "window": [0, 0, 4, 4], "blink": { "seconds": 0 } } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4], "x": { "signal": "mood" } } ] } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4], "x": { "wrap": -1 } } ] } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4], "frame": 1, "frames": 2 } ] } ])" }) {
        EXPECT_FALSE(InstrumentPanel::read(nlohmann::json{ { "displays", nlohmann::json::parse(text) } })) << text;
    }
    EXPECT_FALSE(InstrumentPanel::read(nlohmann::json::array()));

    // Pieces and frames beyond the images.
    for (const auto* text : { R"([ { "window": [10, 0, 8, 4] } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [14, 0, 4, 4] } ] } ])",
             R"([ { "window": [0, 0, 4, 4], "layers": [ { "source": [0, 0, 4, 4], "frame": 0, "frames": 5, "frameStep": [4, 0] } ] } ])" }) {
        const auto panel = InstrumentPanel::read(nlohmann::json{ { "displays", nlohmann::json::parse(text) } });
        ASSERT_TRUE(panel) << text;
        EXPECT_FALSE(panel->fits(glow, parts)) << text;
    }
}

TEST_F(InstrumentsTests, AModelDeclaresItsPanel)
{
    auto document = nlohmann::json::parse(R"({
        "format":"nurcade.world", "version":3,
        "grid":{"columns":1,"rows":1,"cellWidth":512,"cellDepth":512,"defaultWallHeight":512},
        "textures":{"01":{"file":"desk.png"},"02":{"file":"glow.png"},"03":{"file":"parts.png"}},
        "blocks":{"00":{"name":"empty"}},"cells":[["00"]],
        "modelAssets":{"desk":{"texture":"01","indices":[0,1,2],
            "vertices":[[0,0,0,0,1,0,0,0],[1,0,0,0,1,0,1,0],[0,0,1,0,1,0,0,1]],
            "material":{"metallic":0,"roughness":1,"emissiveTexture":"02",
                "instruments":{"texture":"03","displays":[{"window":[0,0,4,4]}]}}}},
        "models":[{"asset":"desk","xCell":0.5,"yCell":0.5,"scaleCells":1,"yawDegrees":0}]
    })");
    WorldJsonLoader loader;
    WorldMap map;
    const auto result = loader.loadFromDocument(document, map, {});
    ASSERT_TRUE(result.success);
    ASSERT_EQ(map.getModels().size(), 1u);
    const auto& panel = map.getModels()[0].mesh->material->instruments;
    ASSERT_TRUE(panel);
    EXPECT_EQ(panel->partsTexture, 3);
    EXPECT_TRUE(map.usesModelTexture(3));

    auto& material = document["modelAssets"]["desk"]["material"];
    for (const auto* parts : { "09", "" }) {
        material["instruments"]["texture"] = parts;
        EXPECT_FALSE(loader.loadFromDocument(document, map, {}).success) << parts;
    }
    material["instruments"]["texture"] = "03";
    material["instruments"]["displays"] = nlohmann::json::array();
    EXPECT_FALSE(loader.loadFromDocument(document, map, {}).success);
}

} // namespace
