// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

// The Linux player so far: explore a world, fight its enemies and collect what they guard.
// The HUD, sound, menus, save points and the guide still live in the Windows player.

#include "ActorSounds.h"
#include "Arsenal.h"
#include "Combat.h"
#include "EventText.h"
#include "FrameBuffer.h"
#include "Lifts.h"
#include "OpenGLRenderer.h"
#include "Pickups.h"
#include "PlayerLife.h"
#include "RenderSceneView.h"
#include "SceneAssets.h"
#include "SimulationClock.h"
#include "VirtualClock.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <charconv>
#include <cmath>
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
    if (scene.sprites.bodyBlocksPath(previous, camera.getPosition(), playerRadius(*scene.map))) {
        camera.setPos(previous);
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
        m_life.immortal = immortal;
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
    const std::string& message() const noexcept { return m_message; } // Empty when there is nothing new.

    // Enemies and props stay as the player left them.
    void enterLevel(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start = {})
    {
        m_combat.syncActorStates(m_scene.sprites);
        m_combat.syncPropStates();
        const auto weapons = m_arsenal.state();
        load(layer, start);
        m_arsenal.restore(weapons);
        m_entry = { layer, start, m_combat.ledger, m_kit, weapons };
    }

    void jumpToLevel(const std::string& layer)
    {
        m_lifts.reset();
        enterLevel(layer);
    }

    void moveFloorSelection(int offset) noexcept { m_lifts.moveSelection(offset); }
    void chooseFloor(std::size_t floor)
    {
        m_message.clear();
        say(m_lifts.selectFloor(floor, m_scene.layer, m_kit));
    }
    void leaveFloorSelection() { m_lifts.cancelSelection(); }

    // Returns true when another level has been loaded.
    bool advance(const bool* keys, double seconds)
    {
        m_messageSeconds -= seconds;
        if (m_messageSeconds <= 0.0) {
            m_message.clear();
        }
        bool moving = false;
        if (m_life.alive() && !m_lifts.ride() && !m_lifts.panel().visible) {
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

        m_scene.sprites.setPlayerBody(camera.getPosition(), playerRadius(map));
        for (const auto& notice : collectPickups(
                camera, map, m_scene.sprites, m_combat, m_life, m_kit, m_arsenal)) {
            say(notice.message);
        }

        switch (m_life.update(seconds, PlayerLife::energyDrainPerSecond)) {
        case PlayerLife::Event::None:
            break;
        case PlayerLife::Event::RespawnDue:
            restartLevel();
            return true;
        case PlayerLife::Event::GameOver:
            m_life.restart();
            start(m_assets.startLayer());
            return true;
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
    // The game as it was when the player entered the level.
    struct LevelEntry {
        std::string layer;
        std::optional<SceneLoader::PlayerStart> start;
        SpriteLedger ledger;
        PlayerKit kit;
        Arsenal::State weapons;
    };

    void load(const std::string& layer, const std::optional<SceneLoader::PlayerStart>& start)
    {
        m_scene = m_assets.load(layer, start, m_combat, m_arsenal);
        m_scene.map->setDoorKeyring(m_kit.keys);
    }

    void start(const std::string& layer)
    {
        m_combat.ledger = {};
        m_kit = {};
        load(layer, {});
        resetPlayer();
        m_entry = { layer, {}, {}, {}, m_arsenal.state() };
    }

    void restartLevel()
    {
        m_combat.ledger = m_entry.ledger;
        m_kit = m_entry.kit;
        load(m_entry.layer, m_entry.start);
        m_arsenal.restore(m_entry.weapons);
        resetPlayer();
    }

    void resetPlayer()
    {
        m_life.stats.maxHealth = std::max(1.0, m_scene.playerStats.maxHealth);
        m_life.stats.health = std::clamp(m_scene.playerStats.health, 0.0, m_life.stats.maxHealth);
        m_life.damageFlashSeconds = 0.0;
        m_life.revive();
        m_lifts.reset();
        m_lifts.cancelSelection(); // The level may start inside a lift.
    }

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
            m_message = message;
            m_messageSeconds = 4.0;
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
    LevelEntry m_entry;
    TurnRamp m_turn;
    std::string m_message;
    double m_messageSeconds = 0.0;
};

// Plain text until the player has a HUD: what the player carries, the last message and the lift floors.
std::vector<std::string> statusLines(const Game& game)
{
    std::string status = "Health " + std::to_string(std::lround(game.life().stats.health))
        + "   Lives " + std::to_string(game.life().livesRemaining);
    if (const auto* weapon = game.arsenal().active()) {
        status += "   " + prettifyEventName(weapon->name());
        if (weapon->usesAmmo()) {
            status += " " + std::to_string(weapon->ammoInMagazine()) + "/" + std::to_string(weapon->reserveAmmo());
        }
    }
    for (const auto& key : game.kit().keys) {
        status += "   " + key + " key";
    }

    std::vector<std::string> lines;
    const auto& lifts = game.lifts();
    if (lifts.panel().visible) {
        for (std::size_t floor = 0; floor < lifts.layerOrder().size(); ++floor) {
            const auto& layer = lifts.layerOrder()[floor];
            const auto* route = lifts.routeTo(layer, game.kit());
            lines.push_back((floor == lifts.panel().selectedIndex ? "> " : "  ") + std::to_string(floor + 1) + ". "
                + lifts.displayName(layer)
                + (layer == game.currentLayer() ? " [current floor]"
                    : !route ? " [no direct route]"
                    : !game.kit().opens(route->requiredKey) ? " [" + route->requiredKey + " key]" : ""));
        }
        lines.emplace_back();
    }
    lines.push_back(game.message());
    lines.push_back(std::move(status));
    return lines;
}

const FrameBuffer& draw(OpenGLRenderer& renderer, Game& game, int width, int height)
{
    const auto& scene = game.scene();
    return renderer.render({ *scene.camera, *scene.map, scene.sprites.all(), game.arsenal().active() },
        width, height, scene.lighting, OpenGLProjection::Panoramic);
}

void saveFrame(const FrameBuffer& frame, const std::string& file)
{
    const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurfaceFrom(static_cast<int>(frame.width()), static_cast<int>(frame.height()),
            SDL_PIXELFORMAT_XRGB8888, const_cast<void*>(frame.data()), static_cast<int>(frame.pitchBytes())),
        &SDL_DestroySurface);
    check(surface && SDL_SaveBMP(surface.get(), file.c_str()), "Could not save the screenshot");
}

// Shows finished frames in the visible window.
class Presenter {
public:
    Presenter(int width, int height, bool fullscreen)
    {
        check(SDL_CreateWindowAndRenderer("nuRCADE Player", width, height,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0),
            &m_window, &m_renderer), "Could not open the player window");
        SDL_SetRenderVSync(m_renderer, 1);
    }
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;
    ~Presenter()
    {
        SDL_DestroyTexture(m_texture);
        SDL_DestroyRenderer(m_renderer);
        SDL_DestroyWindow(m_window);
    }

    SDL_Window* window() const noexcept { return m_window; }

    void toggleFullscreen()
    {
        SDL_SetWindowFullscreen(m_window, !(SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN));
    }

    // Tints the frame red while the player is hurt or dying.
    void show(const FrameBuffer& frame, const Game& game)
    {
        const auto width = static_cast<int>(frame.width());
        const auto height = static_cast<int>(frame.height());
        if (!m_texture || m_texture->w != width || m_texture->h != height) {
            SDL_DestroyTexture(m_texture);
            m_texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_XRGB8888,
                SDL_TEXTUREACCESS_STREAMING, width, height);
            check(m_texture, "Could not create the frame texture");
        }
        check(SDL_UpdateTexture(m_texture, nullptr, frame.data(), static_cast<int>(frame.pitchBytes())),
            "Could not upload the frame");
        check(SDL_RenderTexture(m_renderer, m_texture, nullptr, nullptr), "Could not show the frame");
        tint(255, game.life().damageFlashOpacity());
        tint(170, game.life().deathOverlayOpacity());
        write(statusLines(game), height);
        check(SDL_RenderPresent(m_renderer), "Could not show the frame");
    }

private:
    // White on a dark shadow, in the bottom left corner.
    void write(const std::vector<std::string>& lines, int height)
    {
        const auto scale = std::max(1.0f, std::round(static_cast<float>(height) / 360.0f));
        constexpr float spacing = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * 1.5f;
        SDL_SetRenderScale(m_renderer, scale, scale);
        auto y = static_cast<float>(height) / scale - spacing * (static_cast<float>(lines.size()) + 0.5f);
        for (const auto& line : lines) {
            SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
            SDL_RenderDebugText(m_renderer, spacing + 1.0f, y + 1.0f, line.c_str());
            SDL_SetRenderDrawColor(m_renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(m_renderer, spacing, y, line.c_str());
            y += spacing;
        }
        SDL_SetRenderScale(m_renderer, 1.0f, 1.0f);
    }

    void tint(Uint8 red, double opacity)
    {
        if (opacity > 0.0) {
            SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(m_renderer, red, 0, 0, static_cast<Uint8>(std::lround(opacity * 255.0)));
            SDL_RenderFillRect(m_renderer, nullptr);
        }
    }

    SDL_Window* m_window = nullptr;
    SDL_Renderer* m_renderer = nullptr;
    SDL_Texture* m_texture = nullptr;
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
            if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) {
                continue;
            }
            const auto key = event.key.key;
            if (chooseFloor(game, key)) {
                continue;
            }
            if (key == SDLK_ESCAPE || key == SDLK_F11) {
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
        presenter.show(draw(renderer, game, width, height), game);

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
            saveFrame(draw(renderer, game, options.width, options.height), options.screenshot);
        }
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE Player: " << error.what() << '\n';
        status = 1;
    }
    SDL_Quit();
    return status;
}
