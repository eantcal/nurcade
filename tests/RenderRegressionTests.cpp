// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.
//
// Visual-regression guard for the software renderer. Renders the shared
// deterministic benchmark scene over a fixed camera path and hashes every
// framebuffer pixel. Any optimization that is meant to preserve output must
// keep this hash unchanged; a changed hash means the rendered image changed.
//
// The golden hash is produced by nuRCADEBenchmark on this toolchain. If the
// renderer is intentionally changed (or the toolchain changes the
// floating-point result), re-run the benchmark and update kGoldenFrameHash.

#include "BenchmarkScene.h"
#include "ColorKeyRoom.h"
#include "RaycastEngine.h"
#include "WorldJsonLoader.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

// Baseline produced by nuRCADEBenchmark (Release, MSVC x64).
constexpr uint64_t kGoldenFrameHash = 0x55062e8779065d7eULL;

uint64_t renderBenchmarkHash()
{
    auto scene = bench::buildScene();
    Player player = bench::makePlayer();
    RaycastEngine engine(bench::kScale);

    const auto path = bench::cameraPath(player, bench::kRegressionFrames);
    return bench::renderPathAndHash(engine, player, scene.map, scene.sprites, path);
}

} // namespace

TEST(RenderRegressionTests, BenchmarkSceneFrameHashIsStable)
{
    const uint64_t hash = renderBenchmarkHash();
    EXPECT_EQ(kGoldenFrameHash, hash)
        << "Rendered output changed. If this change is intentional, re-run "
           "nuRCADEBenchmark and update kGoldenFrameHash to 0x" << std::hex
        << hash << "ULL.";
}

TEST(RenderRegressionTests, BenchmarkSceneHashIsDeterministic)
{
    EXPECT_EQ(renderBenchmarkHash(), renderBenchmarkHash());
}

TEST(RenderRegressionTests, BenchmarkSceneProducesVariedOutput)
{
    auto scene = bench::buildScene();
    Player player = bench::makePlayer();
    RaycastEngine engine(bench::kScale);

    engine.renderToFrameBuffer({ player, scene.map, scene.sprites }, bench::kProjResX, bench::kProjResY);

    // A correctly rendered frame is neither blank nor a single flat color.
    const auto& fb = engine.frameBuffer();
    const auto first = fb.pixel(0, 0);
    bool foundDifferent = false;
    for (uint32_t y = 0; y < fb.height() && !foundDifferent; ++y) {
        for (uint32_t x = 0; x < fb.width(); ++x) {
            if (fb.pixel(x, y) != first) {
                foundDifferent = true;
                break;
            }
        }
    }
    EXPECT_TRUE(foundDifferent);

    const auto& profile = engine.lastRenderProfile();
    EXPECT_GE(profile.totalMs, 0.0);
}

TEST(RenderRegressionTests, ColorKeyWallPartiallyOccludesSpriteBehindIt)
{
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(colorKeyRoom::kWorld, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);

    colorKeyRoom::installTextures(map);

    constexpr int width = 96;
    constexpr int height = 72;
    const auto player = colorKeyRoom::makeCamera(width, height);
    RaycastEngine engine(4096);
    engine.setDepthShadingLevel(1.0);
    const std::array sprites{ colorKeyRoom::makeSprite() };

    engine.renderToFrameBuffer({ player, map, sprites }, width, height);

    const auto& frame = engine.frameBuffer();
    EXPECT_EQ(colorKeyRoom::kSpriteColor, frame.pixel(width / 2, height / 2 - 8));
    EXPECT_EQ(colorKeyRoom::kPanelColor, frame.pixel(width / 2, height / 2 + 8));

    engine.renderToFrameBuffer({ player, map }, width, height);
    EXPECT_EQ(colorKeyRoom::kWallColor, frame.pixel(width / 2, height / 2 - 8));
    EXPECT_EQ(colorKeyRoom::kPanelColor, frame.pixel(width / 2, height / 2 + 8));

    EXPECT_TRUE(map.hasPlayerStart());
    EXPECT_DOUBLE_EQ(3.25, map.getPlayerCellPos().first);
    EXPECT_DOUBLE_EQ(1.25, map.getPlayerCellPos().second);
}

// The build on GitHub uses Visual Studio 2022. Later versions accept longer literals, so only this test tells.
TEST(ShaderSourceTests, FitTheLiteralsOfVisualStudio2022)
{
    std::ifstream file(std::filesystem::path(NURCADE_REPO_DIR) / "src/render/OpenGLRenderer.cpp");
    const std::string source{ std::istreambuf_iterator<char>(file), {} };
    std::size_t literals = 0;
    for (auto start = source.find("R\"("); start != std::string::npos; start = source.find("R\"(", start)) {
        const auto end = source.find(")\"", start);
        ASSERT_NE(end, std::string::npos);
        EXPECT_LE(end - start, 16380U) << source.substr(start, 120);
        start = end;
        ++literals;
    }
    EXPECT_GT(literals, 5U);
}
