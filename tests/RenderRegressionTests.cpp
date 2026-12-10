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
#include "RaycastEngine.h"
#include "WorldJsonLoader.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <memory>
#include <utility>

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
    constexpr auto room = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": { "columns": 5, "rows": 3, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64 },
        "playerStart": { "xCell": 3.25, "yCell": 1.25, "facingDegrees": 0 },
        "textures": {
            "01": { "name": "wall", "file": "wall.png" },
            "02": { "name": "cutout", "file": "cutout.png" }
        },
        "blocks": {
            "00": { "name": "open" },
            "01": {
                "name": "wall",
                "walls": [{ "kind": "solid", "texture": "01", "bottom": 0, "top": 64 }]
            },
            "02": {
                "name": "cutout",
                "walls": [{ "kind": "transparent", "texture": "02", "bottom": 0, "top": 64 }]
            }
        },
        "cells": [
            ["01", "01", "01", "01", "01"],
            ["01", "00", "02", "00", "01"],
            ["01", "01", "01", "01", "01"]
        ]
    })";

    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(room, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);

    const auto panelColor = makeColor(0, 0, 220);
    const auto spriteColor = makeColor(220, 0, 0);
    const auto wallColor = makeColor(0, 220, 0);
    constexpr MapCell::TextureResourceKey spriteKey = 0x105;
    map.applyTexture(0x01, bench::makeCheckerTexture(64, wallColor, wallColor));
    auto panel = std::make_shared<Texture>(64, 64);
    // The top half stays black, the legacy color key. The bottom half is opaque.
    for (uint32_t y = 32; y < panel->height(); ++y) {
        for (uint32_t x = 0; x < panel->width(); ++x) {
            panel->setPixel(x, y, panelColor);
        }
    }
    map.applyTexture(0x02, panel);
    map.applyTexture(spriteKey, bench::makeCheckerTexture(64, spriteColor, spriteColor));

    constexpr int width = 96;
    constexpr int height = 72;
    Player player(0, 0, 60, width, height);
    player.setPos({ 96.0, 96.0 });
    player.setAlpha(player.deg360() - player.degHalfVisual()); // Look east.
    RaycastEngine engine(4096);
    engine.setDepthShadingLevel(1.0);
    Sprite sprite;
    sprite.x = 224.0;
    sprite.y = 96.0;
    sprite.scale = 64.0;
    sprite.frames = DirectionalSpriteFrames({ { spriteKey } });
    const std::array<Sprite, 1> sprites{ std::move(sprite) };

    engine.renderToFrameBuffer({ player, map, sprites }, width, height);

    const auto& frame = engine.frameBuffer();
    EXPECT_EQ(spriteColor, frame.pixel(width / 2, height / 2 - 8));
    EXPECT_EQ(panelColor, frame.pixel(width / 2, height / 2 + 8));

    engine.renderToFrameBuffer({ player, map }, width, height);
    EXPECT_EQ(wallColor, frame.pixel(width / 2, height / 2 - 8));
    EXPECT_EQ(panelColor, frame.pixel(width / 2, height / 2 + 8));

    EXPECT_TRUE(map.hasPlayerStart());
    EXPECT_DOUBLE_EQ(3.25, map.getPlayerCellPos().first);
    EXPECT_DOUBLE_EQ(1.25, map.getPlayerCellPos().second);
}
