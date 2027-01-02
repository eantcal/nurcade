// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Combat.h"
#include "GuideRoute.h"
#include "GuideYield.h"
#include "Recording.h"
#include "RenderSceneView.h"
#include "SceneLoader.h"
#include "Texture.h"
#include "WorldMap.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

class Arsenal;
class Lifts;
class Mission;
class Player;
class SpriteCollection;
struct PlayerKit;
struct PlayerLife;

// The game as the guide sees it.
struct GuideScene {
    const Player& player;
    const WorldMap& map;
    SpriteCollection& sprites;
    const Combat& combat;
    const PlayerLife& life;
    const PlayerKit& kit;
    const Arsenal& arsenal;
    const Mission& mission;
    const Lifts& lifts;
    const std::string& layer;
    bool canProject = true; // The renderer draws holograms.
    bool talking = false; // Somebody is speaking. Tips can wait.
    bool listening = false; // New instructions wait too.
    HologramTools* tools = nullptr; // Without them the guide only reads the recordings.
};

// The robot that leads the player to the next objective and projects the floor map.
class Guide {
public:
    explicit Guide(std::function<void(const std::string& message)> say);

    static bool isGuide(const SceneLoader::SpriteInstance& instance) noexcept;
    // The arrival is the player start of a lift ride. Otherwise the robot starts where the level places it.
    static void prepare(Sprite& robot, const SceneLoader::PlayerStart* arrival, double cell);

    void enterLevel(std::size_t spriteIndex = kInvalidSpriteIndex); // Invalid on levels without a guide.
    void forgetTips() // For a new game.
    {
        m_tips = {};
        m_remarked.clear();
    }

    bool present() const noexcept { return m_body.index != kInvalidSpriteIndex; }
    std::size_t spriteIndex() const noexcept { return m_body.index; }
    std::optional<WorldMap::Point2d> position(const SpriteCollection& sprites) const; // While visible.

    // The lift should wait a moment.
    bool boarding(const SpriteCollection& sprites) const;
    // The side of the cabin where it stands. Set it again after a ride.
    double cabinSide() const noexcept { return m_body.cabinSide; }
    void setCabinSide(double side) noexcept { m_body.cabinSide = side; }

    // Call it at every simulation step while the player is alive.
    void update(const GuideScene& scene, double seconds);

    // Reads a recording to the player. The drive that it came in flies into the robot.
    void play(const Recording& recording, std::size_t driveSprite = kInvalidSpriteIndex);
    bool playing() const noexcept { return m_recording.active(); }
    void stopPlaying() noexcept;

    void toggleProjection() noexcept;
    void updateProjection(const GuideScene& scene, double seconds);
    const Hologram* hologram() const noexcept { return m_projection.picture.image ? &m_projection.picture : nullptr; }
    bool mapIsProjected() const noexcept; // The corner map is not needed.

    const std::string& label() const noexcept { return m_body.label; } // The objective. Empty without a guide.
    std::string direction(const Player& player, const WorldMap& map) const; // Where to turn now.

private:
    struct Target;
    struct Tips {
        bool map = false;
        bool hologram = false;
        bool radar = false;
        bool supplies = false;
        bool health = false;
        bool weapons = false;
        bool flashlight = false;
        bool battery = false;
    };
    struct Body {
        std::optional<GuideLift> lift;
        double speechDelay = 0;
        double cabinSide = 0;
        std::size_t index = kInvalidSpriteIndex;
        double cooldown = 0;
        std::string label;
        WorldMap::Point2d lastPlayer{};
        WorldMap::Point2d destination{};
        WorldMap::Point2d next{};
        std::vector<WorldMap::Point2d> path; // The way to the place where it should lead. Starts with the next waypoint.
        WorldMap::Point2d velocity{};
        bool travelling = false; // Fast enough to look where it goes.
        std::optional<WorldMap::Point2d> turn;
        std::vector<WorldMap::Point2d> route; // From the player to the destination.
        GuideYield yield;
        std::optional<WorldMap::Point2d> stage; // While it reads a recording.
        std::optional<WorldMap::Point2d> unreachable; // A weapon that no way leads to.
        std::optional<WorldMap::Point2d> aside; // Where it steps to let the player pass.
        double behind = 0; // How far it is from the place where it should lead.
        double hold = 0; // Stays aside for a moment instead of squeezing past the player.
        double detour = 1; // The side it takes around the player and other bodies.
        double stuckSeconds = 0;
        double cabinDepth = GuideLift::seatDepth;
    };
    // The floor map in the air above the guide.
    struct Projection {
        bool wanted = false;
        Texture image;
        Hologram picture;
        double clock = 0;
        double repaint = 0;
        double steadySeconds = 0;
        double shift = 0;
        double lookedAway = 0;
    };
    // A drive on its way from the player to the robot.
    struct Drive {
        std::size_t sprite = kInvalidSpriteIndex;
        double seconds = 0;
        WorldMap::Point2d from{};
        double height = 0;
    };

    std::optional<Target> target(const GuideScene& scene) const;
    void say(const std::string& message);
    void advanceRecording(const GuideScene& scene, double seconds);
    bool insertDrive(const GuideScene& scene, double seconds); // True while it flies.
    void offerTip(const GuideScene& scene);
    bool remark(const GuideScene& scene); // On what the player sees nearby. Returns false when there is nothing to say.
    std::optional<GuideLift> findLift(const GuideScene& scene) const;
    // Where it projects a recording, in front of the player.
    std::optional<WorldMap::Point2d> stageFor(const GuideScene& scene, const Sprite& robot) const;
    bool positionFree(const GuideScene& scene, const Sprite& robot, WorldMap::Point2d p) const;
    std::optional<WorldMap::Point2d> liftWaitingSpot(
        const GuideScene& scene, const Sprite& robot, const GuideLift& lift) const;
    bool place(const GuideScene& scene, Sprite& robot, WorldMap::Point2d player);

    std::function<void(const std::string&)> m_say;
    RecordingPlayer m_recording;
    double m_recordingWait = 0; // Until the robot is near enough to project it.
    Drive m_drive;
    Tips m_tips;
    std::set<std::string> m_remarked; // Said already.
    Body m_body;
    Projection m_projection;
};
