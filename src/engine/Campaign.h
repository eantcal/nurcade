// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Arsenal.h"

// What the player takes from one world of a story to the next. Keys and maps stay behind.
struct CampaignProgress {
    int score = 0;
    double seconds = 0.0;
    Arsenal::State weapons;
    bool flashlight = false;
    bool flashlightOn = false;
    double flashlightCharge = 1.0;
};
