// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Player.h"
#include "Sprite.h"
#include "WorldMap.h"

#include <memory>

namespace colorKeyRoom {

inline constexpr auto kWorld = R"({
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

// Both renderers compare the same packed pixels. The Windows presenter uses BGRA.
inline const Color kWallColor = makeColor(63, 139, 91);
inline const Color kPanelColor = makeColor(191, 103, 47);
inline const Color kSpriteColor = makeColor(56, 103, 225);
inline const Color kSpriteColorKey = makeColor(255, 0, 255);
inline constexpr MapCell::TextureResourceKey kSpriteKey = 0x105;

inline void installTextures(WorldMap& map)
{
    auto wall = std::make_shared<Texture>(64, 64);
    auto panel = std::make_shared<Texture>(64, 64);
    auto sprite = std::make_shared<Texture>(64, 64);
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            wall->setPixel(x, y, kWallColor);
            const bool hole = y >= 14 && y < 31
                && ((x >= 4 && x < 16) || (x >= 23 && x < 42) || (x >= 49 && x < 61));
            // An opaque alpha byte ensures this hole depends on the RGB key.
            panel->setPixel(x, y, hole ? 0xff000000u : kPanelColor);

            const bool inShape = x >= 12 && x < 52 && y >= 8 && y < 56;
            sprite->setPixel(x, y, inShape ? kSpriteColor : kSpriteColorKey);
        }
    }

    map.applyTexture(0x01, std::move(wall));
    map.applyTexture(0x02, std::move(panel));
    map.applyTexture(kSpriteKey, std::move(sprite));
}

inline Player makeCamera(int width, int height)
{
    Player camera(0, 0, 60, width, height);
    camera.setPos({ 96.0, 96.0 });
    camera.setAlpha(camera.deg360() - camera.degHalfVisual());
    return camera;
}

inline Sprite makeSprite()
{
    Sprite sprite;
    sprite.x = 224.0;
    sprite.y = 96.0;
    sprite.scale = 64.0;
    sprite.transparentColor = kSpriteColorKey;
    sprite.frames = DirectionalSpriteFrames({ { kSpriteKey } });
    return sprite;
}

} // namespace colorKeyRoom
