// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "TextureLoader.h"

#include <cstddef>
#include <windows.h>

// A PNG file in memory, in its own size.
std::shared_ptr<Texture> loadTextureFromMemory(const void* data, std::size_t size);

std::shared_ptr<Texture> loadTextureFromBitmap(HDC hdc,
    HBITMAP hBitmap,
    int width,
    int height);
