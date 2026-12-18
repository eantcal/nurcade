// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

// First step of the Linux player: walk through the levels of a world.
// Combat, HUD, sound and lifts still live in the Windows player.

#include "OpenGLRenderer.h"
#include "FrameBuffer.h"
#include "RenderSceneView.h"
#include "SceneAssets.h"
#include "SimulationClock.h"
#include "VirtualClock.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <charconv>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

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
                  " [--fullscreen] [--quality=fast] [--screenshot=file.bmp]");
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

void walk(LoadedScene& scene, int offset, int rays = 0)
{
    auto& camera = *scene.camera;
    const auto previous = camera.getPosition();
    camera.moveTo(offset, *scene.map, rays);
    const auto radius = std::max(4.0, std::min(scene.map->getCellDx(), scene.map->getCellDy()) / 8.0);
    if (scene.sprites.bodyBlocksPath(previous, camera.getPosition(), radius)) {
        camera.setPos(previous);
    }
}

void simulate(LoadedScene& scene, TurnRamp& turn, const bool* keys, double seconds)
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

    scene.map->advanceDynamicTextures(seconds);
    scene.map->updateDoors(camera.getX(), camera.getY(), {}, seconds);
    scene.sprites.advanceAnimations(seconds);
}

const FrameBuffer& draw(OpenGLRenderer& renderer, const LoadedScene& scene, int width, int height)
{
    return renderer.render({ *scene.camera, *scene.map, scene.sprites.all() },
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

    void show(const FrameBuffer& frame)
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
        check(SDL_RenderTexture(m_renderer, m_texture, nullptr, nullptr) && SDL_RenderPresent(m_renderer),
            "Could not show the frame");
    }

private:
    SDL_Window* m_window = nullptr;
    SDL_Renderer* m_renderer = nullptr;
    SDL_Texture* m_texture = nullptr;
};

void play(const Options& options, SceneAssets& assets, LoadedScene scene, OpenGLRenderer& renderer, VirtualClock clock)
{
    Presenter presenter(options.width, options.height, options.fullscreen);
    TurnRamp turn;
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
            if (key == SDLK_ESCAPE || key == SDLK_F11) {
                presenter.toggleFullscreen();
            }
            else if (key == SDLK_H) {
                clock.setHour(clock.hours() + 1.0);
            }
            else if (key >= SDLK_1 && key <= SDLK_9 && key - SDLK_1 < assets.layers().size()) {
                scene = assets.load(assets.layers()[key - SDLK_1]);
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
            simulate(scene, turn, keys, SimulationClock::stepSeconds);
        }
        scene.lighting.solarMinute = clock.minuteOfDay();

        int width = 0;
        int height = 0;
        check(SDL_GetWindowSizeInPixels(presenter.window(), &width, &height), "Could not read the window size");
        if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(presenter.window()) & SDL_WINDOW_MINIMIZED)) {
            SDL_Delay(50);
            continue;
        }
        presenter.show(draw(renderer, scene, width, height));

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
        SceneAssets assets(options.world);
        auto scene = assets.load(options.layer.empty() ? assets.startLayer() : options.layer);
        VirtualClock clock;
        if (options.hour) {
            clock.setHour(*options.hour);
        }
        scene.lighting.solarMinute = clock.minuteOfDay();

        OpenGLRenderer renderer(SceneAssets::wallProjectionScale);
        renderer.setAntialiasing(options.samples);
        std::cout << "OpenGL " << renderer.driverDescription() << std::endl;
        if (options.screenshot.empty()) {
            play(options, assets, std::move(scene), renderer, clock);
        }
        else {
            saveFrame(draw(renderer, scene, options.width, options.height), options.screenshot);
        }
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE Player: " << error.what() << '\n';
        status = 1;
    }
    SDL_Quit();
    return status;
}
