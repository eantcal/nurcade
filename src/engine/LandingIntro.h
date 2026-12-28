// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Instruments.h"
#include "Player.h"
#include "RenderSceneView.h"
#include "Voice.h"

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

// The arrival that opens a world. The player may first watch the flight from inside the model. Then it
// descends, seen from the ground, and may lower its ramp. Nothing else moves meanwhile.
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

    const Player& camera() const noexcept { return flying() ? m_approach->camera : m_camera; }
    // What somebody in the cabin says. Times are seconds from the start of the flight.
    struct Line {
        double start = 0.0;
        double end = 0.0;
        std::string speaker;
        std::string text;
        std::optional<Voice> voice; // Read aloud where the player has voices.
    };
    const Line* line() const noexcept; // Now, or null.
    const Line* startedLine() const noexcept; // The line that began in the latest advance(), or null.

    // What the instruments on board show. Leaves the time alone.
    void measure(InstrumentReadings& readings) const;

    bool flying() const noexcept { return m_approach && m_approach->elapsed < m_approach->seconds; }
    // Moves the camera and the models to the current moment. The result is valid until the next call.
    std::span<const ModelPose> pose(const WorldMap& map);

    // The sprites that stand inside the model travel with it. Call it after pose().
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
        double x;
        double y;
        double facingRadians;
        double verticalOffset;
        double height; // Ground included.
    };

    using Vector = std::array<double, 3>; // X, height and Z.

    // The flight to the landing place, seen from the cabin.
    struct Approach {
        Player camera;
        std::vector<Vector> path; // The origin of the model along a smooth curve, at equal distances.
        Vector target{}; // The nose points at it.
        std::vector<Line> lines;
        Vector eyeStart; // Forward, height and right, from the origin of the model.
        Vector eyeEnd;
        double seconds = 0.0;
        double dive = 0.0; // How far the nose turns down in the end, in radians.
        double lookDown = 0.0; // Fraction of the height of the picture.
        double elapsed = 0.0;
        double previous = -1.0; // elapsed before the latest advance().
        // The model now.
        Vector origin{};
        double heading = 0.0;
        double pitch = 0.0; // The nose points down, in radians.
        double step = 0.0; // How far the passenger has walked to the windscreen, from 0 to 1.

        void move();
        double travelled(double moment) const noexcept; // Share of the path.
        Vector at(double moment) const noexcept; // The origin of the model.
        Vector place(double forward, double height, double right) const;
    };

    static std::optional<Approach> readApproach(const nlohmann::json& world, const WorldMap& map, const Player& player);
    // From the place of the model at rest to the one in flight.
    Vector inFlight(const Vector& point) const;
    std::span<const ModelPose> flightPose(const WorldMap& map);

    double lift() const noexcept;

    LandingIntro(const Player& camera, std::size_t modelIndex)
        : m_camera(camera)
        , m_modelIndex(modelIndex)
    {
    }

    Player m_camera;
    std::size_t m_modelIndex;
    std::vector<std::size_t> m_fittings; // Models fixed to the first one.
    std::optional<Approach> m_approach;
    Vector m_origin{}; // Of the model at rest.
    double m_metre = 1.0; // World units.
    double m_heading = 0.0; // Where its nose points at rest, in radians.
    std::optional<std::vector<Passenger>> m_passengers;
    double m_descent = 0.0; // World units.
    std::optional<Ramp> m_ramp;
    double m_elapsed = 0.0;
    bool m_dropshipAudio = false;
    std::stop_source m_audioStop;
    std::vector<ModelPose> m_poses;
};
