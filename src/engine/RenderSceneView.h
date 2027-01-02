// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Sprite.h"

#include <cstddef>
#include <array>
#include <span>

class Plasma;
struct InstrumentReadings;
class Player;
class ViewWeapon;
class WorldMap;

inline constexpr std::array<float, 16> kIdentityModelTransform{
    1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 1, 0,
    0, 0, 0, 1
};

struct ModelPose {
    std::size_t modelIndex;
    std::array<float, 16> transform = kIdentityModelTransform;
};

class Texture;

// A translucent picture that shines in the air and always faces the camera.
struct Hologram {
    const Texture* image = nullptr; // Straight alpha, BGRA in memory. The renderer uploads it at every frame.
    double x = 0;
    double y = 0;
    double bottom = 0; // Height in world units, ground included.
    double width = 0;
    double height = 0;
    double opacity = 0;
};

// Borrowed, read-only scene data. The caller keeps it alive for the frame.
struct RenderSceneView {
    const Player& camera;
    const WorldMap& map;
    std::span<const Sprite> sprites{};
    const ViewWeapon* viewWeapon = nullptr;
    std::span<const ModelPose> modelPoses{};
    const Hologram* hologram = nullptr; // Only the OpenGL renderer draws it.
    double flashlight = 0.0; // Strength of the light in the hand of the player, up to one. Only in the OpenGL renderer.
    const Plasma* plasma = nullptr; // Shots in flight and burns. Only the OpenGL renderer draws them.
    const InstrumentReadings* instruments = nullptr; // For the displays of vehicles. Only in the OpenGL renderer.
    double cameraRoll = 0.0; // Radians. Positive leans to the right. Only in the panoramic OpenGL projection.
};
