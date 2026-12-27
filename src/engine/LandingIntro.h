// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Player.h"
#include "RenderSceneView.h"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>
#include <vector>

class SpriteCollection;
class WorldMap;

inline constexpr std::string_view kDropshipAsset = "Tevy dropship";

// The arrival that opens a world: a model descends and may lower its ramp. Nothing else moves meanwhile.
class LandingIntro {
public:
    // Receives a file relative to the world and a volume in percent.
    using PlaySound = std::function<void(const char* file, int volumePercent, std::stop_token stop)>;

    // Returns nothing when the world has no arrival.
    static std::optional<LandingIntro> create(const nlohmann::json& world, const WorldMap& map, const Player& player);

    // Returns false when the arrival is over.
    bool advance(double seconds, const PlaySound& play);

    void silence(); // Stops the sounds. Later ones still play.
    bool hasRamp() const noexcept { return m_ramp.has_value(); }

    const Player& camera() const noexcept { return m_camera; }
    // Moves the camera and the models to the current moment. The result is valid until the next call.
    std::span<const ModelPose> pose();

    // The sprites that stand inside the model come down with it.
    void carry(SpriteCollection& sprites, const WorldMap& map);
    void setDown(SpriteCollection& sprites) const; // Puts them back in their places.

private:
    struct Ramp {
        std::size_t modelIndex;
        std::array<float, 3> hinge;
        float axisX;
        float axisZ;
        float closedAngle;

        ModelPose pose(float angle, float lift) const noexcept;
    };

    struct Passenger {
        std::size_t spriteIndex;
        double verticalOffset;
    };

    double lift() const noexcept;

    LandingIntro(const Player& camera, std::size_t modelIndex)
        : m_camera(camera)
        , m_modelIndex(modelIndex)
    {
    }

    Player m_camera;
    std::size_t m_modelIndex;
    std::vector<std::size_t> m_fittings; // Models fixed to the first one.
    std::optional<std::vector<Passenger>> m_passengers;
    double m_descent = 0.0; // World units.
    std::optional<Ramp> m_ramp;
    double m_elapsed = 0.0;
    bool m_dropshipAudio = false;
    std::stop_source m_audioStop;
    std::vector<ModelPose> m_poses;
};
