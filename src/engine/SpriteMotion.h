// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

// Physical state of a rigged body. It follows the sprite's real movement, so the
// steps match the speed and the weight shifts without any help from the game rules.
// Angles are in radians and turn like the facing angle.
struct SpriteMotion {
    bool started = false;
    double x = 0.0;
    double y = 0.0;
    double velocityX = 0.0; // Smoothed, in world units per second.
    double velocityY = 0.0;
    double turnRate = 0.0;
    double walkSeconds = 0.0; // Phase of the legs while another animation plays above them.
    double stepWeight = 0.0; // How much the legs move while the body stands or shoots.
    bool backwards = false;
    double strideRate = 1.0; // Playback speed of the walk that keeps the feet from sliding.
    double torsoYaw = 0.0;
    double headYaw = 0.0;
    double leanForward = 0.0;
    double leanSide = 0.0; // Toward the model's +X side.

    // Recoil from a hit: a damped spring.
    double flinchPitch = 0.0;
    double flinchRoll = 0.0;
    double flinchPitchRate = 0.0;
    double flinchRollRate = 0.0;
};
