// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

namespace opaqueRoom {

inline constexpr char kWorld[] = R"({
    "format": "nurcade.world",
    "version": 2,
    "grid": { "columns": 3, "rows": 3, "cellWidth": 64, "cellDepth": 96, "defaultWallHeight": 96 },
    "playerStart": { "xCell": 1.125, "yCell": 1.1041666667, "facingDegrees": 57 },
    "textures": {
        "01": { "file": "wall.png" },
        "02": { "file": "floor.png" },
        "03": { "file": "ceiling.png" },
        "04": { "file": "west_face.png" }
    },
    "blocks": {
        "00": {
            "floor": { "texture": "02", "height": 0 },
            "ceiling": { "texture": "03", "height": 96 }
        },
        "01": { "walls": [{ "texture": "01" }] },
        "02": { "walls": [{ "texture": "01", "faceTextures": { "west": "04" } }] }
    },
    "cells": [
        ["01", "01", "01"],
        ["01", "00", "02"],
        ["01", "01", "01"]
    ]
})";

} // namespace opaqueRoom
