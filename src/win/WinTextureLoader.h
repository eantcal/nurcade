// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2018
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "TextureLoader.h"

#include <windows.h>

std::shared_ptr<Texture> loadTextureFromBitmap(HDC hdc,
    HBITMAP hBitmap,
    int width,
    int height);
