// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Game.h"

#include "AssetPath.h"
#include "Cheats.h"
#include "EventText.h"
#include "Footing.h"
#include "MissionPanel.h"
#include "SdlAudio.h"
#include "TextureLoader.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <utility>

namespace {

constexpr int kStepDistance = 10;
constexpr int kWalkingFactor = 2;
constexpr int kRunningFactor = 4;
constexpr const char* kFootstepDirectory = "effects/footsteps/";
constexpr const char* kDemoDirectory = "res/worlds/demo_embedded/";

double playerRadius(const WorldMap& map)
{
    return std::max(4.0, std::min(map.getCellDx(), map.getCellDy()) / 8.0);
}

Arsenal::Controls weaponControls(const bool* keys)
{
    Arsenal::Controls controls{ .fire = keys[SDL_SCANCODE_SPACE], .reload = keys[SDL_SCANCODE_R],
        .aim = keys[SDL_SCANCODE_Z] };
    const bool jumping = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]; // To another level.
    for (std::size_t index = 0; index < controls.select.size(); ++index) {
        controls.select[index] = !jumping && keys[SDL_SCANCODE_1 + index];
    }
    controls.unarmed = !jumping && keys[SDL_SCANCODE_0];
    return controls;
}

std::shared_ptr<Texture> loadHudImage(const std::string& file)
{
    return std::filesystem::exists(file) ? loadTextureFromFile(file, 0, 0) : nullptr;
}

std::string dataFolder = "nurcade";

} // namespace

void setPlayerDataFolder(const std::string& name)
{
    dataFolder = name;
}

std::filesystem::path playerDataFile(const std::string& name)
{
    const auto variable = [](const char* name) {
        const auto* value = std::getenv(name);
        return std::filesystem::path(value ? value : "");
    };
    auto directory = variable("XDG_DATA_HOME");
    if (!directory.is_absolute()) {
        directory = variable("HOME") / ".local/share";
    }
    directory /= dataFolder;
    std::error_code error; // Without the folder the scores last until the player closes.
    std::filesystem::create_directories(directory, error);
    return directory / name;
}

void TurnRamp::advance(Player& camera, const WorldMap& map, int direction, double seconds)
{
    if (direction == 0 || direction != m_direction) {
        m_degreesPerSecond = map.getPlayerTurnBaseDegPerSec();
        m_pendingSteps = 0.0;
    }
    else {
        m_degreesPerSecond = std::min(map.getPlayerTurnMaxDegPerSec(),
            m_degreesPerSecond + map.getPlayerTurnAccelDegPerSecSq() * seconds);
    }
    m_direction = direction;
    if (direction == 0) {
        return;
    }
    m_pendingSteps += m_degreesPerSecond * seconds * camera.deg360() / 360.0;
    const auto steps = static_cast<int>(m_pendingSteps);
    m_pendingSteps -= steps;
    camera.rotate(direction * steps);
}

Game::Game(SceneAssets& assets, SdlAudio& audio, const Settings& settings)
    : m_assets(assets)
    , m_audio(audio)
    , m_sounds([this](const std::string& file, int volumePercent, std::stop_token stop) {
        playSound(file, volumePercent, std::move(stop));
    })
    , m_tools(assets.directory(), loadHudImage)
    , m_guide([this](const std::string& message) { say("Guide: " + message); })
    , m_companion([this](const std::string& message) { say(m_mission.plan().captiveName + ": " + message); })
    , m_campaign(settings.campaign)
{
    m_combat.difficulty = settings.saved ? settings.saved->difficulty : settings.difficulty;
    m_lifts.load(assets.world());
    m_mission.load(assets.worldFile(), assets.world(), m_combat.difficulty);
    m_images.loadPortraits(assets.directory(), loadHudImage);
    m_life.immortal = settings.immortal;
    m_life.unlimitedAttempts = m_mission.plan().restartOnDeath;
    m_life.onDeath = [this] { say("Energy depleted"); };
    if (settings.saved) {
        resume(*settings.saved);
        return;
    }
    start(settings.layer.empty() ? assets.startLayer() : settings.layer, settings.intro && settings.layer.empty());
}

void Game::load(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start)
{
    m_sounds.reset();
    m_scene = m_assets.load(layer, start, m_combat, m_arsenal);
    m_combat.enterLevel(*m_scene.map, layer);
    m_scene.map->setDoorKeyring(m_kit.keys);
    m_guide.enterLevel(m_scene.guideSprite);
    m_companion.enterLevel(m_scene.sprites, m_scene.companionSprite);
    m_goalLocked = true; // Whoever arrives by train is already on board.
    m_footsteps.reset();
    m_events.clear();
    const auto& music = m_scene.music;
    m_audio.playMusic(music.enabled && !music.file.empty() ? joinPath(m_assets.directory(), music.file) : std::string(),
        music.loop, music.volumePercent);
}

void Game::start(const std::string& layer, bool intro)
{
    m_combat.ledger = {};
    m_kit = {};
    m_guide.forgetTips();
    m_guide.stopPlaying();
    m_completed = false;
    m_purged = false;
    m_endingHeard = false;
    m_missionStatus = false;
    m_missionSeconds = 0.0;
    load(layer, {});
    if (!m_campaign.weapons.entries.empty()) {
        if (!m_mission.plan().losesWeapons) {
            m_arsenal.restore(m_campaign.weapons);
        }
        m_kit.flashlight = m_campaign.flashlight;
        m_kit.flashlightOn = m_campaign.flashlightOn;
        m_kit.flashlightCharge = m_campaign.flashlightCharge;
    }
    m_life.stats.maxHealth = std::max(1.0, m_scene.playerStats.maxHealth);
    m_life.stats.health = std::clamp(m_scene.playerStats.health, 0.0, m_life.stats.maxHealth);
    m_life.damageFlashSeconds = 0.0;
    m_life.revive();
    leaveLift();
    m_savePoints.reset();
    m_checkpoint = GameCheckpoint::take(m_scene.layer, progress());
    m_intro = intro ? LandingIntro::create(m_assets.world(), *m_scene.map, *m_scene.camera) : std::nullopt;
    m_briefing = intro && !m_mission.plan().briefing.empty();
}

std::string Game::savingRefusal() const
{
    if (m_intro) {
        return "Wait for the landing before saving.";
    }
    if (m_lifts.ride() || m_lifts.shaking()) {
        return "Wait for the end of the ride before saving.";
    }
    return m_completed || !m_life.alive() ? "The game cannot be saved now." : std::string();
}

SavedGame Game::save(double hour)
{
    const auto& world = m_assets.worldFile();
    return {
        .world = std::filesystem::absolute(world),
        .label = savedGameLabel(m_lifts.displayName(m_scene.layer)),
        .difficulty = m_combat.difficulty,
        .hour = hour,
        .missionSeconds = m_missionSeconds,
        .livesRemaining = m_life.livesRemaining,
        .energyPointSeconds = m_life.energyPointSeconds,
        .campaign = m_campaign,
        .current = SavedGame::withoutWorld(GameCheckpoint::take(m_scene.layer, progress()), world),
        .recovery = SavedGame::withoutWorld(m_checkpoint, world)
    };
}

void Game::resume(const SavedGame& saved)
{
    m_campaign = saved.campaign;
    const auto current = SavedGame::forWorld(saved.current, m_assets.worldFile());
    m_combat.ledger = current.ledger;
    m_kit = current.kit;
    load(current.layerId, {});
    current.restore(progress(), m_guide.spriteIndex());
    m_companion.rejoin();
    m_checkpoint = SavedGame::forWorld(saved.recovery, m_assets.worldFile());
    m_life.livesRemaining = saved.livesRemaining;
    m_life.energyPointSeconds = saved.energyPointSeconds;
    m_missionSeconds = saved.missionSeconds;
    leaveLift();
    say("Saved game loaded");
}

void Game::enterLevel(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start)
{
    m_combat.syncActorStates(m_scene.sprites);
    m_combat.syncPropStates();
    const auto weapons = m_arsenal.state();
    load(layer, start);
    m_arsenal.restore(weapons);
}

void Game::jumpToLevel(const std::string& layer)
{
    if (m_completed || !m_life.alive()) {
        return;
    }
    skipLanding();
    endBriefing();
    m_lifts.reset();
    m_savePoints.cancel();
    enterLevel(layer);
    say("Arrived at " + m_lifts.displayName(layer));
}

void Game::restart()
{
    m_life.restart();
    start(m_assets.startLayer(), true);
}

bool Game::restoreCheckpoint()
{
    m_guide.stopPlaying();
    const bool moves = m_checkpoint.layerId != m_scene.layer;
    if (moves) {
        m_combat.ledger = m_checkpoint.ledger;
        load(m_checkpoint.layerId, {});
    }
    m_checkpoint.restore(progress(), m_guide.spriteIndex());
    m_companion.rejoin();
    m_life.stats.health = std::clamp(m_life.stats.health, 1.0, std::max(1.0, m_life.stats.maxHealth));
    m_life.damageFlashSeconds = 0.0;
    m_life.revive();
    leaveLift();
    say(m_life.unlimitedAttempts ? "Back at the start of " + m_lifts.displayName(m_checkpoint.layerId) : "Recovery data restored");
    return moves;
}

// The player may start inside a lift: its panel opens only after stepping out and in again.
void Game::leaveLift()
{
    m_lifts.reset();
    m_lifts.cancelSelection();
}

GameProgress Game::progress()
{
    return { *m_scene.camera, *m_scene.map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal };
}

GuideScene Game::guideScene()
{
    return { *m_scene.camera, *m_scene.map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal,
        m_mission, m_lifts, m_scene.layer, !m_completed, m_sounds.speechSecondsRemaining > 0.0,
        m_companion.talking(), &m_tools };
}

RenderSceneView Game::view()
{
    if (m_intro) {
        const auto poses = m_intro->pose(*m_scene.map);
        m_intro->carry(m_scene.sprites, *m_scene.map);
        m_intro->measure(m_instruments);
        return { m_intro->camera(), *m_scene.map, m_scene.sprites.all(), nullptr, poses, nullptr, 0.0, &m_intro->effects(), &m_instruments,
            m_intro->roll() };
    }
    m_lifts.measure(m_scene.layer, m_instruments);
    return { *m_scene.camera, *m_scene.map, m_scene.sprites.all(), m_arsenal.active(), {}, m_guide.hologram(),
        m_kit.flashlightStrength(), &m_combat.plasma, &m_instruments };
}

HudView Game::hud(std::string clock, std::string performance)
{
    const bool guided = !m_guide.label().empty();
    return {
        .minimap = { *m_scene.map, *m_scene.camera, m_scene.sprites, m_combat, m_kit, m_lifts, m_scene.layer },
        .mapProjected = m_guide.mapIsProjected(),
        .life = m_life,
        .arsenal = m_arsenal,
        .events = m_events,
        .nowMs = nowMs(),
        .keyImage = [this](const std::string& key) {
            return m_images.key(key, m_assets.directory(), loadHudImage);
        },
        .portrait = m_images.portrait(m_life.stats.health / std::max(1.0, m_life.stats.maxHealth)),
        .clock = std::move(clock),
        .objective = guided ? m_guide.label() : m_mission.objective(m_kit, m_lifts, m_combat),
        .guide = guided ? "Guide  |  " + m_guide.direction(*m_scene.camera, *m_scene.map) : std::string(),
        .performance = std::move(performance),
        .mission = missionLine()
    };
}

void Game::say(const std::string& message)
{
    if (!message.empty()) {
        addEvent(m_events, message, nowMs());
    }
}

void Game::skipLanding()
{
    if (!m_intro) {
        return;
    }
    const bool ramp = m_intro->hasRamp() && !m_intro->departs();
    m_intro->silence();
    m_intro->setDown(m_scene.sprites);
    m_intro.reset();
    if (ramp) {
        say("Use the rear ramp to reach the rooftop.");
    }
}

std::string Game::missionLine() const
{
    if (!m_life.unlimitedAttempts) {
        return {};
    }
    return missionProgress(missionStats());
}

void Game::endBriefing()
{
    m_briefing = false;
}

void Game::toggleMissionStatus()
{
    if (m_mission.hasStatus() && !m_completed && !landing() && !briefing()) {
        m_missionStatus = !m_missionStatus;
    }
}

CampaignProgress Game::campaign() const
{
    return { m_summary.totalScore(), m_summary.totalSeconds(), m_arsenal.state(),
        m_kit.flashlight, m_kit.flashlightOn, m_kit.flashlightCharge };
}

void Game::toggleMap()
{
    if (m_intro || briefing() || m_completed || !m_guide.present() || !m_life.alive()) {
        return;
    }
    if (m_kit.mapUnlocked) {
        m_guide.toggleProjection();
    }
    else {
        say("Find a computer to unlock the map");
    }
}

void Game::switchFlashlight()
{
    if (m_intro || briefing() || m_completed || !m_life.alive()) {
        return;
    }
    if (m_kit.switchFlashlight()) {
        playSound(kFlashlightSound);
    }
    else {
        say(m_kit.missingLight());
    }
}

void Game::toggleImmortality()
{
    m_life.immortal = !m_life.immortal;
    say(m_life.immortal ? "Immortality on" : "Immortality off");
}

void Game::giveAllKeys()
{
    say(::giveAllKeys(m_kit));
    m_scene.map->setDoorKeyring(m_kit.keys);
}

void Game::giveAllWeapons()
{
    say(::giveAllWeapons(m_arsenal));
}

void Game::refillAmmo()
{
    say(::refillAmmo(m_arsenal));
}

void Game::refillEnergy()
{
    if (m_life.alive()) {
        say(::refillEnergy(m_life));
    }
}

void Game::chooseFloor(std::size_t floor)
{
    say(m_lifts.selectFloor(floor, m_scene.layer, m_kit));
    if (const auto& ride = m_lifts.ride()) {
        playDoor(ride->row, ride->column);
    }
}

void Game::leaveFloorSelection()
{
    m_lifts.cancelSelection();
    say("Destination selection cancelled");
}

void Game::answerSavePoint(bool confirmed)
{
    if (confirmed) {
        m_checkpoint = GameCheckpoint::take(m_scene.layer, progress());
        m_savePoints.confirm();
        say("Recovery data secured");
    }
    else {
        m_savePoints.cancel();
        say("Recovery cancelled");
    }
}

void Game::walk(int offset, int rays)
{
    auto& camera = *m_scene.camera;
    const auto previous = camera.getPosition();
    camera.moveTo(offset, *m_scene.map, rays);
    // The guide moves out of the way. It never stops the player.
    if (m_scene.sprites.bodyBlocksPlayer(previous, camera.getPosition(), playerRadius(*m_scene.map),
            m_scene.sprites.get(m_guide.spriteIndex()))) {
        camera.setPos(previous);
    }
    else {
        softenStep(camera, *m_scene.map, previous);
    }
}

void Game::movePlayer(const bool* keys, double seconds)
{
    auto& camera = *m_scene.camera;
    const auto previous = camera.getPosition();
    const int side = int(keys[SDL_SCANCODE_RIGHT]) - int(keys[SDL_SCANCODE_LEFT]);
    const int forward = int(keys[SDL_SCANCODE_UP]) - int(keys[SDL_SCANCODE_DOWN]);
    const int look = int(keys[SDL_SCANCODE_PAGEUP]) - int(keys[SDL_SCANCODE_PAGEDOWN]);
    const bool running = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];

    // Through a telescopic sight the same movement looks larger.
    const auto* weapon = m_arsenal.active();
    const auto zoom = weapon ? weapon->zoom() : 1.0;
    m_turn.advance(camera, *m_scene.map, running ? 0 : side, seconds / zoom);
    if (running && side != 0) {
        walk(-side * kStepDistance, -camera.deg90());
    }
    if (forward != 0) {
        walk(forward * kStepDistance * (running ? kRunningFactor : kWalkingFactor));
    }
    ViewTilt::setReach(camera, *m_scene.map, ViewTilt::kTurnedDegrees);
    m_tilt.advance(camera, *m_scene.map, look, seconds, zoom);
    if (keys[SDL_SCANCODE_END]) {
        camera.setCenterProj(0.9);
    }
    else if (keys[SDL_SCANCODE_HOME]) {
        camera.setCenterProj(0.1);
    }
    if (const auto step = m_footsteps.advance(
            *m_scene.map, previous, camera.getPosition(), running && forward != 0)) {
        playStep(*step);
    }
}

void Game::useWeapon(const bool* keys)
{
    const auto action = m_arsenal.operate(weaponControls(keys));
    if (action.fired) {
        const auto& weapon = *m_arsenal.active();
        if (action.fireSound && !weapon.fireSoundPath().empty()) {
            m_audio.playEffect(weapon.fireSoundPath(), 100);
        }
        m_combat.alertActors(actorScene(), weapon);
        if (m_combat.firePlayerWeapon(actorScene(), weapon) && !weapon.hitSoundPath().empty()) {
            m_audio.playEffect(weapon.hitSoundPath(), 100);
        }
    }
    if (action.reloaded) {
        announceReload();
    }
}

void Game::announceReload()
{
    say(formatEventMessage(m_scene.map->messageLog().weaponReload, prettifyEventName(m_arsenal.active()->name())));
}

void Game::playSound(const std::string& file, int volumePercent, std::stop_token stop)
{
    if (!file.empty()) {
        m_audio.playEffect(joinPath(m_assets.directory(), translatedSound(file)), volumePercent, std::move(stop));
    }
}

void Game::playStep(const Footsteps::Step& step)
{
    // Worlds without their own steps borrow those of the demo.
    const auto file = kFootstepDirectory + step.file;
    if (!m_audio.playEffect(joinPath(m_assets.directory(), file), step.volumePercent)) {
        m_audio.playEffect(kDemoDirectory + file, step.volumePercent);
    }
}

void Game::playDoor(int row, int column)
{
    // A lift announces its ride or arrival just before its own door opens.
    if (m_lastDoor == std::pair(row, column) && m_playedSeconds - m_lastDoorSeconds < 0.75) {
        return;
    }
    m_lastDoor = { row, column };
    m_lastDoorSeconds = m_playedSeconds;
    if (const auto* block = m_scene.map->blockAtCell(row, column)) {
        playSound(block->door.openSound, block->door.openSoundVolumePercent);
    }
}

void Game::completeMission()
{
    if (m_completed) {
        return;
    }
    const auto& camera = *m_scene.camera;
    // The player may walk about while the last enemies fall.
    const auto state = m_purged || m_endingHeard ? GoalState::Reached : m_mission.goalState(m_scene.layer, camera.getRow(m_scene.map->getCellDy()),
        camera.getCol(m_scene.map->getCellDx()), m_kit, m_combat);
    const auto& plan = m_mission.plan();
    if (state != GoalState::Reached) {
        const bool locked = state == GoalState::Locked;
        if (locked && !m_goalLocked) {
            say(lockedGoalMessage(plan, missionStats()));
        }
        m_goalLocked = locked;
        return;
    }
    if (plan.purge && !m_purged) {
        m_purged = true;
        m_combat.startPurge(actorScene());
        playSound(plan.purgeSound);
        say(plan.purgeMessage);
    }
    if (plan.endingSeconds > 0.0 && !m_endingHeard) {
        m_endingHeard = true;
        m_combat.startTruce(plan.endingSeconds);
        playSound(plan.endingSound);
        say(plan.endingMessage);
    }
    if (m_combat.purging() || m_combat.truce()) {
        return;
    }
    m_completed = true;
    m_summary.begin(missionStats(), m_missionSeconds, playerDataFile("leaderboard.json").string(),
        { plan.completionTitle, plan.nextWorld.empty() ? std::string() : plan.nextWorldPrompt,
            m_campaign.score, m_campaign.seconds });
}

bool Game::advance(const bool* keys, double seconds)
{
    m_playedSeconds += seconds;
    m_instruments[InstrumentReadings::Time] = m_playedSeconds;
    if (m_intro) {
        if (!m_intro->advance(seconds, [this](const char* file, int volumePercent, std::stop_token stop) {
                playSound(file, volumePercent, std::move(stop));
            })) {
            skipLanding();
        }
        return false;
    }
    if (m_briefing) {
        return false;
    }
    bool moving = false;
    if (m_life.alive() && !m_completed && !m_lifts.ride() && !m_lifts.panel().visible && !savePointOpen()) {
        const auto previous = m_scene.camera->getPosition();
        movePlayer(keys, seconds);
        moving = m_scene.camera->getPosition() != previous;
        useWeapon(keys);
    }
    auto& map = *m_scene.map;
    auto& camera = *m_scene.camera;
    auto bodies = m_combat.actorPositions(m_scene.sprites);
    if (const auto guide = m_guide.position(m_scene.sprites)) {
        bodies.push_back(*guide);
    }
    if (const auto companion = m_companion.position(m_scene.sprites)) {
        bodies.push_back(*companion);
    }
    std::vector<WorldMap::DoorEvent> doors;
    map.advanceDynamicTextures(seconds);
    map.updateDoors(camera.getX(), camera.getY(), bodies, seconds, &doors);
    for (const auto& door : doors) {
        if (door.type == WorldMap::DoorEvent::Type::OpeningStarted) {
            playDoor(door.row, door.column);
        }
    }
    if (!m_lifts.ride() && !m_lifts.shaking()) {
        easeViewHeight(camera, map, m_scene.sprites, m_combat);
    }

    const auto lift = m_lifts.update(m_scene.layer, camera, map, seconds,
        m_guide.boarding(m_scene.sprites) || m_companion.boarding());
    if (lift.panelOpened) {
        say("Choose destination");
    }
    if (lift.arrival) {
        const auto& arrival = *lift.arrival;
        const auto cabinSide = m_guide.cabinSide();
        enterLevel(arrival.toLayer,
            arrival.hasTargetPlayerStart ? std::optional(arrival.targetPlayerStart) : std::nullopt);
        m_lifts.arrive(arrival, *m_scene.map);
        if (arrival.oneWay) {
            m_checkpoint = GameCheckpoint::takeAfterPassage(m_scene.layer, progress());
            say(m_lifts.displayName(m_scene.layer));
            return true;
        }
        if (arrival.hasTargetPlayerStart) {
            m_guide.setCabinSide(cabinSide);
            playDoor(static_cast<int>(std::floor(arrival.targetPlayerStart.yCell)),
                static_cast<int>(std::floor(arrival.targetPlayerStart.xCell)));
        }
        return true;
    }

    if (m_life.alive() && !m_completed && !m_life.unlimitedAttempts && m_savePoints.update(camera, map, m_scene.sprites, m_combat, m_kit,
            m_arsenal, m_mission.stats(m_combat).killedEnemies)) {
        say("Recovery station ready");
    }
    m_scene.sprites.setPlayerBody(camera.getPosition(), playerRadius(map));
    for (const auto& notice : collectPickups(camera, map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal)) {
        playSound(notice.sound ? notice.sound : "");
        say(notice.message);
        if (const auto* recording = m_mission.recording(notice.recording)) {
            if (m_kit.addKey(recording->keyId)) {
                map.setDoorKeyring(m_kit.keys);
            }
            m_guide.play(*recording, notice.spriteIndex);
        }
    }
    if (m_life.alive() && !m_completed) {
        m_guide.update(guideScene(), seconds);
        m_companion.update(guideScene(), m_combat.ledger, seconds);
    }
    m_guide.updateProjection(guideScene(), seconds);

    switch (m_completed ? PlayerLife::Event::None : m_life.update(seconds)) {
    case PlayerLife::Event::None:
        break;
    case PlayerLife::Event::RespawnDue:
        return restoreCheckpoint();
    case PlayerLife::Event::GameOver:
        say("No recovery attempts remaining");
        break;
    }
    m_life.updateDamageFlash(seconds);
    if (m_life.alive() && !m_completed) {
        m_missionSeconds += seconds;
        if (m_kit.drainFlashlight(seconds, m_scene.map->flashlightBatterySeconds())) {
            playSound(kFlashlightSound);
            say(kFlashlightEmptyMessage);
        }
        m_combat.update(actorScene(), seconds, m_kit.flashlightOn);
    }
    m_combat.advanceAnimations(m_scene.sprites, seconds);
    if (m_arsenal.advance(seconds, moving)) {
        announceReload();
    }
    completeMission();
    if (m_completed && m_summary.advance(seconds)) {
        playSound(Combat::rangedAttackSound, 38);
    }
    return false;
}
