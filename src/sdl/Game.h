// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "ActorSounds.h"
#include "Arsenal.h"
#include "Campaign.h"
#include "Checkpoint.h"
#include "Combat.h"
#include "Companion.h"
#include "Footsteps.h"
#include "Guide.h"
#include "Hud.h"
#include "LandingIntro.h"
#include "Lifts.h"
#include "Mission.h"
#include "MissionSummary.h"
#include "Pickups.h"
#include "PlayerLife.h"
#include "SavedGame.h"
#include "SceneAssets.h"
#include "SdlHologramTools.h"
#include "ViewTilt.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

class SdlAudio;

// A file of the player in the data folder of the user.
std::filesystem::path playerDataFile(const std::string& name);
void setPlayerDataFolder(const std::string& name); // Of a finished game. Each one keeps its own files.
inline std::filesystem::path savedGameFile() { return playerDataFile("savegame.json"); }

// Turns at a rate that ramps up while the key is held, like the Windows player.
class TurnRamp {
public:
    void advance(Player& camera, const WorldMap& map, int direction, double seconds);

private:
    int m_direction = 0;
    double m_degreesPerSecond = 0.0;
    double m_pendingSteps = 0.0;
};

// One visit to a world: the current level, the player and what happened on every level.
class Game {
public:
    struct Settings {
        std::string layer; // The start of the world when empty.
        bool intro = true; // Only at the start of the world.
        bool immortal = false;
        Difficulty difficulty = Difficulty::Commander;
        CampaignProgress campaign; // From the previous worlds of the story.
        const SavedGame* saved = nullptr; // Goes on from here instead. Only read by the constructor.
    };

    Game(SceneAssets& assets, SdlAudio& audio, const Settings& settings);
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    LoadedScene& scene() noexcept { return m_scene; }
    const std::string& currentLayer() const noexcept { return m_scene.layer; }
    const PlayerLife& life() const noexcept { return m_life; }
    Difficulty difficulty() const noexcept { return m_combat.difficulty; }
    const PlayerKit& kit() const noexcept { return m_kit; }
    const Lifts& lifts() const noexcept { return m_lifts; }
    bool savePointOpen() const noexcept { return m_savePoints.panel().visible; }
    bool landing() const noexcept { return m_intro.has_value(); }
    const LandingIntro& intro() const noexcept { return *m_intro; } // Only while landing().
    const LandingIntro::Line* landingLine() const noexcept { return m_intro ? m_intro->line() : nullptr; }
    MissionSummary* summary() noexcept { return m_completed ? &m_summary : nullptr; } // After the goal.
    const Mission& mission() const noexcept { return m_mission; }
    GameCompletionStats missionStats() const { return m_mission.stats(m_combat); }
    bool briefing() const noexcept { return m_briefing && !m_intro; } // The game waits for the player.
    bool missionStatusOpen() const noexcept { return m_missionStatus; }
    CampaignProgress campaign() const; // For the next world, after the goal.
    std::string savingRefusal() const; // Why the game cannot be saved now, or empty.
    SavedGame save(double hour);

    // What the player sees now. Valid until the next step.
    RenderSceneView view();
    HudView hud(std::string clock, std::string performance);

    void say(const std::string& message);
    void jumpToLevel(const std::string& layer);
    void restart(); // Starts the world again.
    void skipLanding();
    void endBriefing();
    void toggleMissionStatus(); // Only in worlds with nodes.
    void toggleMap(); // The hologram of the guide.
    void switchFlashlight();
    void toggleImmortality();

    // The other commands of the Game menu.
    void giveAllKeys();
    void giveAllWeapons();
    void refillAmmo();
    void refillEnergy();

    void moveFloorSelection(int offset) noexcept { m_lifts.moveSelection(offset); }
    void chooseFloor(std::size_t floor);
    void leaveFloorSelection();
    void answerSavePoint(bool confirmed);

    // Runs one simulation step. Returns true when another level has been loaded.
    bool advance(const bool* keys, double seconds);

private:
    void load(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start);
    void start(const std::string& layer, bool intro);
    void resume(const SavedGame& saved);
    // Enemies and props stay as the player left them.
    void enterLevel(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start = {});
    bool restoreCheckpoint(); // Returns true when it is on another level.
    void leaveLift();

    void walk(int offset, int rays = 0);
    void movePlayer(const bool* keys, double seconds);
    void useWeapon(const bool* keys);
    void announceReload();
    void completeMission();
    std::string missionLine() const; // Empty in worlds with lives.

    void playSound(const std::string& file, int volumePercent = 100, std::stop_token stop = {});
    void playStep(const Footsteps::Step& step);
    void playDoor(int row, int column);

    GameProgress progress();
    GuideScene guideScene();
    ActorScene actorScene() { return { *m_scene.camera, *m_scene.map, m_scene.sprites }; }
    std::uint64_t nowMs() const noexcept { return static_cast<std::uint64_t>(m_playedSeconds * 1000.0); }

    SceneAssets& m_assets;
    SdlAudio& m_audio;
    PlayerLife m_life;
    ActorSounds m_sounds;
    Combat m_combat{ m_life, m_sounds };
    PlayerKit m_kit;
    Arsenal m_arsenal;
    Lifts m_lifts;
    LoadedScene m_scene;
    SdlHologramTools m_tools;
    Guide m_guide;
    Companion m_companion;
    std::optional<LandingIntro> m_intro;
    Mission m_mission;
    MissionSummary m_summary;
    CampaignProgress m_campaign;
    bool m_briefing = false;
    bool m_missionStatus = false;
    bool m_goalLocked = false; // The player has been told.
    bool m_completed = false;
    bool m_purged = false; // The enemies of the last level are falling.
    bool m_endingHeard = false; // What the mission plays at its goal has begun.
    double m_missionSeconds = 0.0;
    SavePoints m_savePoints;
    GameCheckpoint m_checkpoint;
    HudImages m_images;
    TurnRamp m_turn;
    ViewTilt m_tilt;
    Footsteps m_footsteps;
    EventLog m_events;
    std::pair<int, int> m_lastDoor{ -1, -1 };
    double m_lastDoorSeconds = 0.0;
    double m_playedSeconds = 0.0;
    InstrumentReadings m_instruments;
};
