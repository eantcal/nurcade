// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

// The Linux player so far: explore a world, fight its enemies and collect what they guard.
// Sound, menus, the guide and the mission ending still live in the Windows player.

#include "ActorSounds.h"
#include "Arsenal.h"
#include "Checkpoint.h"
#include "Combat.h"
#include "EventText.h"
#include "Footing.h"
#include "FrameBuffer.h"
#include "Hud.h"
#include "Lifts.h"
#include "Mission.h"
#include "OpenGLRenderer.h"
#include "Pickups.h"
#include "PlayerLife.h"
#include "RenderSceneView.h"
#include "SceneAssets.h"
#include "SdlHudCanvas.h"
#include "SimulationClock.h"
#include "TextureLoader.h"
#include "VirtualClock.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kStepDistance = 10;
constexpr int kWalkingFactor = 2;
constexpr int kRunningFactor = 4;

struct Options {
    std::string world = "res/worlds/demo_embedded/demo.world.json";
    std::string layer;
    std::string screenshot;
    std::optional<double> hour;
    int width = 1280;
    int height = 720;
    int samples = 4;
    bool fullscreen = false;
    bool immortal = false;
};

template<class Number>
Number parseNumber(std::string_view text)
{
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("Not a number: " + std::string(text));
    }
    return value;
}

Options parseOptions(int argc, char* argv[])
{
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        const auto value = [argument](std::string_view name) {
            return argument.starts_with(name) ? std::optional(argument.substr(name.size())) : std::nullopt;
        };
        if (argument == "--fullscreen") {
            options.fullscreen = true;
        }
        else if (argument == "--immortal") {
            options.immortal = true;
        }
        else if (argument == "--quality=fast") {
            options.samples = 1;
        }
        else if (const auto layer = value("--layer=")) {
            options.layer = *layer;
        }
        else if (const auto hour = value("--hour=")) {
            options.hour = parseNumber<double>(*hour);
        }
        else if (const auto file = value("--screenshot=")) {
            options.screenshot = *file;
        }
        else if (const auto size = value("--size=")) {
            const auto separator = size->find('x');
            if (separator == std::string_view::npos) {
                throw std::invalid_argument("Write the size as --size=1280x720.");
            }
            options.width = parseNumber<int>(size->substr(0, separator));
            options.height = parseNumber<int>(size->substr(separator + 1));
        }
        else if (argument.starts_with("--")) {
            throw std::invalid_argument("Unknown option " + std::string(argument)
                + "\nUsage: nuRCADEPlayer [world.json] [--layer=id] [--hour=8.5] [--size=1280x720]"
                  " [--fullscreen] [--immortal] [--quality=fast] [--screenshot=file.bmp]");
        }
        else {
            options.world = argument;
        }
    }
    return options;
}

void check(bool succeeded, const char* action)
{
    if (!succeeded) {
        throw std::runtime_error(std::string(action) + ": " + SDL_GetError());
    }
}

// Turns at a rate that ramps up while the key is held, like the Windows player.
class TurnRamp {
public:
    void advance(Player& camera, const WorldMap& map, int direction, double seconds)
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

private:
    int m_direction = 0;
    double m_degreesPerSecond = 0.0;
    double m_pendingSteps = 0.0;
};

double playerRadius(const WorldMap& map)
{
    return std::max(4.0, std::min(map.getCellDx(), map.getCellDy()) / 8.0);
}

void walk(LoadedScene& scene, int offset, int rays = 0)
{
    auto& camera = *scene.camera;
    const auto previous = camera.getPosition();
    camera.moveTo(offset, *scene.map, rays);
    if (scene.sprites.bodyBlocksPlayer(previous, camera.getPosition(), playerRadius(*scene.map))) {
        camera.setPos(previous);
    }
    else {
        softenStep(camera, *scene.map, previous);
    }
}

void movePlayer(LoadedScene& scene, TurnRamp& turn, const bool* keys, double seconds)
{
    auto& camera = *scene.camera;
    const int side = int(keys[SDL_SCANCODE_RIGHT]) - int(keys[SDL_SCANCODE_LEFT]);
    const int forward = int(keys[SDL_SCANCODE_UP]) - int(keys[SDL_SCANCODE_DOWN]);
    const int look = int(keys[SDL_SCANCODE_PAGEUP]) - int(keys[SDL_SCANCODE_PAGEDOWN]);
    const bool running = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];

    turn.advance(camera, *scene.map, running ? 0 : side, seconds);
    if (running && side != 0) {
        walk(scene, -side * kStepDistance, -camera.deg90());
    }
    if (forward != 0) {
        walk(scene, forward * kStepDistance * (running ? kRunningFactor : kWalkingFactor));
    }
    if (look != 0) {
        camera.setSlope(camera.getSlope() + look * kStepDistance);
    }
}

Arsenal::Controls weaponControls(const bool* keys)
{
    Arsenal::Controls controls{ .fire = keys[SDL_SCANCODE_SPACE], .reload = keys[SDL_SCANCODE_R] };
    for (std::size_t index = 0; index < controls.select.size(); ++index) {
        controls.select[index] = keys[SDL_SCANCODE_1 + index];
    }
    return controls;
}

// One visit to a world: the current level, the player and what happened on every level.
class Game {
public:
    Game(SceneAssets& assets, const std::string& layer, bool immortal)
        : m_assets(assets)
    {
        m_lifts.load(assets.world());
        m_mission.load(assets.worldFile(), assets.world());
        m_images.loadPortraits(assets.directory(), loadHudImage);
        m_life.immortal = immortal;
        m_life.onDeath = [this] { say("Energy depleted"); };
        start(layer);
    }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    LoadedScene& scene() noexcept { return m_scene; }
    const std::string& currentLayer() const noexcept { return m_scene.layer; }
    const PlayerLife& life() const noexcept { return m_life; }
    const PlayerKit& kit() const noexcept { return m_kit; }
    const Arsenal& arsenal() const noexcept { return m_arsenal; }
    const Lifts& lifts() const noexcept { return m_lifts; }
    const EventLog& events() const noexcept { return m_events; }
    bool savePointOpen() const noexcept { return m_savePoints.panel().visible; }

    HudView hud(std::string clock)
    {
        return {
            .minimap = { *m_scene.map, *m_scene.camera, m_scene.sprites, m_combat, m_kit, m_lifts, m_scene.layer },
            .life = m_life,
            .arsenal = m_arsenal,
            .events = m_events,
            .nowMs = nowMs(),
            .keyImage = [this](const std::string& key) {
                return m_images.key(key, m_assets.directory(), loadHudImage);
            },
            .portrait = m_images.portrait(m_life.stats.health / std::max(1.0, m_life.stats.maxHealth)),
            .clock = std::move(clock),
            .objective = m_mission.objective(m_kit, m_lifts)
        };
    }

    // Enemies and props stay as the player left them.
    void enterLevel(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start = {})
    {
        m_combat.syncActorStates(m_scene.sprites);
        m_combat.syncPropStates();
        const auto weapons = m_arsenal.state();
        load(layer, start);
        m_arsenal.restore(weapons);
    }

    void jumpToLevel(const std::string& layer)
    {
        m_lifts.reset();
        m_savePoints.cancel();
        enterLevel(layer);
    }

    // Starts the world again.
    void restart()
    {
        m_life.restart();
        start(m_assets.startLayer());
    }

    void moveFloorSelection(int offset) noexcept { m_lifts.moveSelection(offset); }
    void chooseFloor(std::size_t floor)
    {
        say(m_lifts.selectFloor(floor, m_scene.layer, m_kit));
    }
    void leaveFloorSelection() { m_lifts.cancelSelection(); }

    void answerSavePoint(bool confirmed)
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

    // Returns true when another level has been loaded.
    bool advance(const bool* keys, double seconds)
    {
        m_playedSeconds += seconds;
        bool moving = false;
        if (m_life.alive() && !m_lifts.ride() && !m_lifts.panel().visible && !savePointOpen()) {
            const auto previous = m_scene.camera->getPosition();
            movePlayer(m_scene, m_turn, keys, seconds);
            moving = m_scene.camera->getPosition() != previous;
            useWeapon(keys);
        }
        auto& map = *m_scene.map;
        auto& camera = *m_scene.camera;
        map.advanceDynamicTextures(seconds);
        map.updateDoors(camera.getX(), camera.getY(), m_combat.actorPositions(m_scene.sprites), seconds);

        const auto lift = m_lifts.update(m_scene.layer, camera, map, seconds);
        if (lift.panelOpened) {
            say("Choose destination");
        }
        if (lift.arrival) {
            enterLevel(lift.arrival->toLayer, lift.arrival->hasTargetPlayerStart
                ? std::optional(lift.arrival->targetPlayerStart) : std::nullopt);
            m_lifts.arrive(*lift.arrival, *m_scene.map);
            return true;
        }

        if (m_life.alive() && m_savePoints.update(camera, map, m_scene.sprites, m_combat, m_kit, m_arsenal,
                m_mission.stats(m_combat).killedEnemies)) {
            say("Recovery station ready");
        }
        if (!m_lifts.ride() && !m_lifts.shaking()) {
            easeViewHeight(camera, map, m_scene.sprites, m_combat);
        }
        m_scene.sprites.setPlayerBody(camera.getPosition(), playerRadius(map));
        for (const auto& notice : collectPickups(
                camera, map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal)) {
            say(notice.message);
        }

        switch (m_life.update(seconds, PlayerLife::energyDrainPerSecond)) {
        case PlayerLife::Event::None:
            break;
        case PlayerLife::Event::RespawnDue:
            return restoreCheckpoint();
        case PlayerLife::Event::GameOver:
            say("No recovery attempts remaining");
            break;
        }
        m_life.updateDamageFlash(seconds);
        if (m_life.alive()) {
            m_combat.update(actorScene(), seconds);
        }
        m_combat.advanceAnimations(m_scene.sprites, seconds);
        if (m_arsenal.advance(seconds, moving)) {
            announceReload();
        }
        return false;
    }

private:
    static std::shared_ptr<Texture> loadHudImage(const std::string& file)
    {
        return std::filesystem::exists(file) ? loadTextureFromFile(file, 0, 0) : nullptr;
    }

    void load(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start)
    {
        m_scene = m_assets.load(layer, start, m_combat, m_arsenal);
        m_scene.map->setDoorKeyring(m_kit.keys);
        m_events.clear();
    }

    void start(const std::string& layer)
    {
        m_combat.ledger = {};
        m_kit = {};
        load(layer, {});
        m_life.stats.maxHealth = std::max(1.0, m_scene.playerStats.maxHealth);
        m_life.stats.health = std::clamp(m_scene.playerStats.health, 0.0, m_life.stats.maxHealth);
        m_life.damageFlashSeconds = 0.0;
        m_life.revive();
        leaveLift();
        m_savePoints.reset();
        m_checkpoint = GameCheckpoint::take(m_scene.layer, progress());
    }

    // Returns true when the checkpoint is on another level.
    bool restoreCheckpoint()
    {
        const bool moves = m_checkpoint.layerId != m_scene.layer;
        if (moves) {
            m_combat.ledger = m_checkpoint.ledger;
            load(m_checkpoint.layerId, {});
        }
        m_checkpoint.restore(progress());
        m_life.stats.health = std::clamp(m_life.stats.health, 1.0, std::max(1.0, m_life.stats.maxHealth));
        m_life.damageFlashSeconds = 0.0;
        m_life.revive();
        leaveLift();
        say("Recovery data restored");
        return moves;
    }

    // The player may start inside a lift: its panel opens only after stepping out and in again.
    void leaveLift()
    {
        m_lifts.reset();
        m_lifts.cancelSelection();
    }

    GameProgress progress()
    {
        return { *m_scene.camera, *m_scene.map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal };
    }
    std::uint64_t nowMs() const noexcept { return static_cast<std::uint64_t>(m_playedSeconds * 1000.0); }

    ActorScene actorScene() { return { *m_scene.camera, *m_scene.map, m_scene.sprites }; }

    void useWeapon(const bool* keys)
    {
        const auto action = m_arsenal.operate(weaponControls(keys));
        if (action.fired) {
            m_combat.alertActors(actorScene(), *m_arsenal.active());
            m_combat.firePlayerWeapon(actorScene(), *m_arsenal.active());
        }
        if (action.reloaded) {
            announceReload();
        }
    }

    void announceReload()
    {
        say(formatEventMessage(m_scene.map->messageLog().weaponReload, prettifyEventName(m_arsenal.active()->name())));
    }

    void say(const std::string& message)
    {
        if (!message.empty()) {
            addEvent(m_events, message, nowMs());
        }
    }

    SceneAssets& m_assets;
    PlayerLife m_life;
    ActorSounds m_sounds;
    Combat m_combat{ m_life, m_sounds };
    PlayerKit m_kit;
    Arsenal m_arsenal;
    Lifts m_lifts;
    LoadedScene m_scene;
    Mission m_mission;
    SavePoints m_savePoints;
    GameCheckpoint m_checkpoint;
    HudImages m_images;
    TurnRamp m_turn;
    EventLog m_events;
    double m_playedSeconds = 0.0;
};

const FrameBuffer& draw(OpenGLRenderer& renderer, Game& game, int width, int height)
{
    const auto& scene = game.scene();
    return renderer.render({ *scene.camera, *scene.map, scene.sprites.all(), game.arsenal().active() },
        width, height, scene.lighting, OpenGLProjection::Panoramic);
}

// Composes finished frames: the 3D view, the red tints and the HUD.
class GameView {
public:
    explicit GameView(SDL_Renderer* renderer)
        : m_renderer(renderer)
        , m_canvas(renderer)
    {
    }

    void compose(const FrameBuffer& frame, Game& game, const VirtualClock& clock)
    {
        const auto width = static_cast<int>(frame.width());
        const auto height = static_cast<int>(frame.height());
        if (!m_frame || m_frame->w != width || m_frame->h != height) {
            m_frame.reset(SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_XRGB8888,
                SDL_TEXTUREACCESS_STREAMING, width, height));
            check(m_frame != nullptr, "Could not create the frame texture");
        }
        check(SDL_UpdateTexture(m_frame.get(), nullptr, frame.data(), static_cast<int>(frame.pitchBytes())),
            "Could not upload the frame");
        check(SDL_RenderTexture(m_renderer, m_frame.get(), nullptr, nullptr), "Could not show the frame");
        const auto& life = game.life();
        tint(255, life.damageFlashOpacity());
        tint(170, life.deathOverlayOpacity());

        const HudRect viewport{ 0, 0, width, height };
        if (life.alive() && !life.gameOver) {
            drawHud(m_canvas, viewport, game.hud(clock.text()));
        }
        drawLifeMessage(m_canvas, viewport, life);
        m_liftButtons = drawLiftPanel(m_canvas, viewport, game.lifts(), game.kit(), game.currentLayer());
        if (game.savePointOpen()) {
            drawSavePointPanel(m_canvas, viewport);
        }
    }

    // The floor whose button is at this point of the last frame.
    std::optional<std::size_t> floorAt(HudPoint point) const
    {
        for (const auto& [button, floor] : m_liftButtons) {
            if (button.contains(point)) {
                return floor;
            }
        }
        return std::nullopt;
    }

private:
    void tint(Uint8 red, double opacity)
    {
        if (opacity > 0.0) {
            SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(m_renderer, red, 0, 0, static_cast<Uint8>(std::lround(opacity * 255.0)));
            SDL_RenderFillRect(m_renderer, nullptr);
        }
    }

    SDL_Renderer* m_renderer;
    SdlHudCanvas m_canvas;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> m_frame{ nullptr, &SDL_DestroyTexture };
    LiftButtons m_liftButtons;
};

void saveScreenshot(const Options& options, OpenGLRenderer& renderer, Game& game, const VirtualClock& clock)
{
    const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(options.width, options.height, SDL_PIXELFORMAT_XRGB8888), &SDL_DestroySurface);
    check(surface != nullptr, "Could not create the screenshot");
    const std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> painter(
        SDL_CreateSoftwareRenderer(surface.get()), &SDL_DestroyRenderer);
    check(painter != nullptr, "Could not draw the screenshot");
    GameView view(painter.get());
    view.compose(draw(renderer, game, options.width, options.height), game, clock);
    check(SDL_RenderPresent(painter.get()) && SDL_SaveBMP(surface.get(), options.screenshot.c_str()),
        "Could not save the screenshot");
}

// The visible window.
class Presenter {
public:
    Presenter(int width, int height, bool fullscreen)
    {
        SDL_Window* window = nullptr;
        SDL_Renderer* renderer = nullptr;
        check(SDL_CreateWindowAndRenderer("nuRCADE Player", width, height,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0),
            &window, &renderer), "Could not open the player window");
        m_window.reset(window);
        m_renderer.reset(renderer);
        SDL_SetRenderVSync(renderer, 1);
        m_view.emplace(renderer);
    }

    SDL_Window* window() const noexcept { return m_window.get(); }

    void toggleFullscreen()
    {
        SDL_SetWindowFullscreen(window(), !(SDL_GetWindowFlags(window()) & SDL_WINDOW_FULLSCREEN));
    }

    void show(const FrameBuffer& frame, Game& game, const VirtualClock& clock)
    {
        m_view->compose(frame, game, clock);
        check(SDL_RenderPresent(m_renderer.get()), "Could not show the frame");
    }

    std::optional<std::size_t> floorAt(SDL_Event click) const
    {
        SDL_ConvertEventToRenderCoordinates(m_renderer.get(), &click);
        return m_view->floorAt({ static_cast<int>(click.button.x), static_cast<int>(click.button.y) });
    }

private:
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> m_window{ nullptr, &SDL_DestroyWindow };
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> m_renderer{ nullptr, &SDL_DestroyRenderer };
    std::optional<GameView> m_view;
};

// Returns true when the key belongs to the open floor list of a lift.
bool chooseFloor(Game& game, SDL_Keycode key)
{
    const auto& lifts = game.lifts();
    if (!lifts.panel().visible) {
        return false;
    }
    if (key >= SDLK_1 && key <= SDLK_9) {
        game.chooseFloor(key - SDLK_1);
    }
    else if (key >= SDLK_KP_1 && key <= SDLK_KP_9) {
        game.chooseFloor(key - SDLK_KP_1);
    }
    else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        game.chooseFloor(lifts.panel().selectedIndex);
    }
    else if (key == SDLK_UP || key == SDLK_W) {
        game.moveFloorSelection(-1);
    }
    else if (key == SDLK_DOWN || key == SDLK_S) {
        game.moveFloorSelection(1);
    }
    else if (key == SDLK_ESCAPE) {
        game.leaveFloorSelection();
    }
    else {
        return false;
    }
    return true;
}

// Returns true when the key answers a question on the screen.
bool answer(Game& game, SDL_Keycode key)
{
    const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER;
    if (chooseFloor(game, key)) {
        return true;
    }
    if (game.savePointOpen() && game.life().alive() && (enter || key == SDLK_ESCAPE)) {
        game.answerSavePoint(enter);
        return true;
    }
    return false;
}

void play(const Options& options, const SceneAssets& assets, Game& game, OpenGLRenderer& renderer, VirtualClock clock)
{
    Presenter presenter(options.width, options.height, options.fullscreen);
    SimulationClock simulation;
    auto previous = SDL_GetTicksNS();
    auto titleTime = previous;
    Uint64 titleFrames = 0;
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                return;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT
                && game.lifts().panel().visible) {
                if (const auto floor = presenter.floorAt(event)) {
                    game.chooseFloor(*floor);
                }
                continue;
            }
            if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) {
                continue;
            }
            const auto key = event.key.key;
            if (answer(game, key)) {
                continue;
            }
            if (game.life().gameOver && (key == SDLK_RETURN || key == SDLK_KP_ENTER)) {
                game.restart();
                renderer.invalidateWorld();
                previous = SDL_GetTicksNS();
            }
            else if (key == SDLK_ESCAPE || key == SDLK_F11) {
                presenter.toggleFullscreen();
            }
            else if (key == SDLK_H) {
                clock.setHour(clock.hours() + 1.0);
            }
            else if (key >= SDLK_F1 && key <= SDLK_F9 && key - SDLK_F1 < assets.layers().size()) {
                game.jumpToLevel(assets.layers()[key - SDLK_F1]);
                renderer.invalidateWorld();
                previous = SDL_GetTicksNS(); // Loading time is not play time.
            }
        }

        const auto now = SDL_GetTicksNS();
        const auto steps = simulation.advance(static_cast<double>(now - previous) / SDL_NS_PER_SECOND);
        previous = now;
        const auto* keys = SDL_GetKeyboardState(nullptr);
        for (int step = 0; step < steps; ++step) {
            clock.advance(SimulationClock::stepSeconds);
            if (game.advance(keys, SimulationClock::stepSeconds)) {
                renderer.invalidateWorld();
                previous = SDL_GetTicksNS();
                break;
            }
        }
        auto& scene = game.scene();
        scene.lighting.solarMinute = clock.minuteOfDay();

        int width = 0;
        int height = 0;
        check(SDL_GetWindowSizeInPixels(presenter.window(), &width, &height), "Could not read the window size");
        if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(presenter.window()) & SDL_WINDOW_MINIMIZED)) {
            SDL_Delay(50);
            continue;
        }
        presenter.show(draw(renderer, game, width, height), game, clock);

        ++titleFrames;
        if (now - titleTime >= SDL_NS_PER_SECOND) {
            const auto rate = titleFrames * SDL_NS_PER_SECOND / (now - titleTime);
            SDL_SetWindowTitle(presenter.window(), ("nuRCADE Player - " + scene.layer + " - " + clock.text()
                + " - " + std::to_string(rate) + " fps").c_str());
            titleTime = now;
            titleFrames = 0;
        }
    }
}

} // namespace

int main(int argc, char* argv[])
{
    int status = 0;
    try {
        const auto options = parseOptions(argc, argv);
        check(SDL_Init(SDL_INIT_VIDEO), "Could not start SDL");
        std::cout << "Loading " << options.world << "..." << std::endl;
        SceneAssets assets(options.world);
        Game game(assets, options.layer.empty() ? assets.startLayer() : options.layer, options.immortal);
        VirtualClock clock;
        if (options.hour) {
            clock.setHour(*options.hour);
        }
        game.scene().lighting.solarMinute = clock.minuteOfDay();

        OpenGLRenderer renderer(SceneAssets::wallProjectionScale);
        renderer.setAntialiasing(options.samples);
        std::cout << "OpenGL " << renderer.driverDescription() << std::endl;
        if (options.screenshot.empty()) {
            play(options, assets, game, renderer, clock);
        }
        else {
            saveScreenshot(options, renderer, game, clock);
        }
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE Player: " << error.what() << '\n';
        status = 1;
    }
    SDL_Quit();
    return status;
}
