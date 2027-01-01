// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Instruments.h"
#include "Plasma.h"
#include "Player.h"
#include "RenderSceneView.h"
#include "Voice.h"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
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
// Instead of landing, the flight may end in a crash. The player then comes to on the ground.
// Or the ship leaves again: it lowers its ramp for the player and flies away. It then rests under the level.
// The model may also be a car that follows a road. The arrival then ends with the drive.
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
    bool departs() const noexcept { return m_departure.has_value(); } // It leaves the player alone.

    const Player& camera() const noexcept { return flying() ? m_approach->camera : m_camera; }
    double roll() const noexcept; // Of the camera, in radians. Positive leans to the right.

    // A color over the whole picture: the flash of the missile, or black.
    struct Veil {
        std::array<std::uint8_t, 3> color{}; // Red, green, blue.
        double opacity = 0.0;
    };
    Veil veil() const noexcept;

    bool crashes() const noexcept { return m_approach && m_approach->crash; }
    bool drives() const noexcept { return m_approach && m_approach->car; }
    const char* title() const noexcept { return drives() ? "On the road" : crashes() ? "Flight home" : m_departure ? "Arrival" : "Rooftop arrival"; }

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

    // The trail of the missile, its explosion and the smoke of the ship that it hits.
    const Plasma& effects() const noexcept { return m_effects; }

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

    struct Crash {
        double hit = 0.0; // Seconds from the start of the flight.
        double dive = 0.0; // How far the nose falls after the hit, in radians.
        double roll = 0.0; // How far the ship leans after the hit, in radians.
        std::optional<std::size_t> missile; // The model that comes toward the ship. It points at +Z.
        double warning = 2.6; // Seconds between its launch and the hit.
        Vector from{ 34.0, 2.5, 11.0 }; // Where it comes from: forward, height and right in cells, seen from the ship.
        double smoke = 0.0; // Until the next puff.
    };

    // After the crash. The player lies on the ground, and somebody speaks to them for the last time.
    struct Aftermath {
        double seconds = 0.0;
        double heightStart = 0.0; // Of the eyes, in cells.
        double heightEnd = 0.0;
        double roll = 0.0; // In radians. The player straightens up.
        double lookDown = 0.0; // Fraction of the height of the picture.
        std::vector<Line> lines;
        std::optional<std::array<double, 2>> speaker; // The place of the sprite that speaks, in world units.
        double death = 0.0; // When it dies.
        std::optional<std::size_t> spriteIndex;
    };

    // The player, seen from outside, on the way down the ramp. Then they watch the ship leave.
    struct Walker {
        std::array<double, 2> rest{}; // The place of the sprite aboard, in world units.
        double start = 0.0; // Seconds from the start of the descent.
        double speed = 0.0; // World units in a second.
        std::vector<Vector> path; // Smooth. Heights count from the landing place.
        std::optional<std::size_t> spriteIndex;
    };

    // The ship lets the player out, closes its ramp and leaves.
    struct Departure {
        double hold = 0.0; // Seconds with the ramp down.
        double seconds = 0.0; // From the take-off until the end.
        std::vector<Vector> path; // Smooth, from the landing place.
        std::vector<Line> lines; // Times count from the start of the descent.
        std::string sound;
        double watching = 0.0; // Where the player on the ground looks at first, in radians.
        std::optional<Walker> walker;
    };

    // Turns with the road, together with the hands that hold it.
    struct SteeringWheel {
        std::size_t modelIndex;
        Vector hub; // Forward, height and right, from the origin of the car.
        double tilt; // How far its face leans up, in radians.
    };

    // The flight to the landing place, seen from the cabin.
    struct Approach {
        Player camera;
        std::vector<Vector> path; // The origin of the model along a smooth curve, at equal distances.
        Vector target{}; // The nose points at it.
        std::vector<Line> lines;
        Vector eyeStart; // Forward, height and right, from the origin of the model.
        Vector eyeEnd;
        double seconds = 0.0;
        double walk = 5.0; // Seconds until the passenger stands at the end of their way.
        double dive = 0.0; // How far the nose turns down in the end, in radians.
        double lookDown = 0.0; // Fraction of the height of the picture.
        double elapsed = 0.0;
        double previous = -1.0; // elapsed before the latest advance().
        // The model now.
        Vector origin{};
        double heading = 0.0;
        double pitch = 0.0; // The nose points down, in radians.
        double step = 0.0; // How far the passenger has walked to the windscreen, from 0 to 1.
        double roll = 0.0; // The right side leans down, in radians.
        double shake = 0.0; // Of the camera, from 0 to 1.
        std::optional<Crash> crash;
        bool car = false; // It turns with the road and stays level.
        std::optional<SteeringWheel> wheel;
        double steering = 0.0; // How far the wheel turns to the right, in radians.
        std::vector<std::size_t> hidden; // Models that nobody sees before the end of the path.

        void move();
        double travelled(double moment) const noexcept; // Share of the path.
        Vector at(double moment) const noexcept; // The origin of the model.
        Vector place(double forward, double height, double right) const;
    };

    static std::optional<Approach> readApproach(const nlohmann::json& world, const WorldMap& map, const Player& player);
    static std::vector<Line> readLines(const nlohmann::json& config);
    void readCrash(const nlohmann::json& world, const WorldMap& map);
    void readDeparture(const nlohmann::json& world, const WorldMap& map);
    double takeOff() const noexcept; // The moment of the departure, in m_elapsed.
    bool leaving() const noexcept { return m_departure && !flying() && m_elapsed >= takeOff(); }
    void moveAway(); // The ship along the path of the departure.
    void watchShip(); // The player on the ground follows it with their eyes.
    void addShipPoses(); // The hull, what is fixed to it and the closed ramp, where the approach has them.
    bool advanceCrash(double seconds, const PlaySound& play); // After the flight.
    ModelPose missilePose(const WorldMap& map) const;
    Vector missileAt(double left) const; // Seconds before the hit.
    void advanceEffects(double seconds);
    void animateSpeaker(SpriteCollection& sprites);
    void moveWalker(SpriteCollection& sprites, const WorldMap& map);
    const std::vector<Line>* lines() const noexcept; // Of the current phase, or null.
    // From the place of the model at rest to the one in flight.
    Vector inFlight(const Vector& point) const;
    std::span<const ModelPose> flightPose(const WorldMap& map);
    ModelPose wheelPose(const ModelPose& car) const;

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
    std::optional<Aftermath> m_aftermath;
    std::optional<Departure> m_departure;
    double m_rise = 0.0; // From the place of the models at rest to the landing place. Only with a departure.
    double m_ground = 0.0; // Height of the landing place.
    double m_elapsed = 0.0;
    double m_previous = -1.0; // m_elapsed before the latest advance().
    bool m_dropshipAudio = false;
    std::stop_source m_audioStop;
    Plasma m_effects;
    std::vector<ModelPose> m_poses;
};
