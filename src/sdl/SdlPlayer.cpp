// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

// The Linux player. Menus, speech and captures still live in the Windows player.

#include "FrameBuffer.h"
#include "Game.h"
#include "Hud.h"
#include "OpenGLRenderer.h"
#include "RenderSceneView.h"
#include "SceneAssets.h"
#include "SdlAudio.h"
#include "SdlHudCanvas.h"
#include "SimulationClock.h"
#include "VirtualClock.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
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
    bool intro = true;
    double playedSeconds = 0.0; // Before the screenshot.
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
        else if (argument == "--skip-intro") {
            options.intro = false;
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
        else if (const auto seconds = value("--after=")) {
            options.playedSeconds = parseNumber<double>(*seconds);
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
                  " [--fullscreen] [--immortal] [--skip-intro] [--quality=fast]"
                  " [--screenshot=file.bmp [--after=seconds]]");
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

const FrameBuffer& draw(OpenGLRenderer& renderer, Game& game, int width, int height)
{
    return renderer.render(game.view(), width, height, game.scene().lighting, OpenGLProjection::Panoramic);
}

// Composes finished frames: the 3D view, the red tints and the HUD.
class GameView {
public:
    explicit GameView(SDL_Renderer* renderer)
        : m_renderer(renderer)
        , m_canvas(renderer)
    {
    }

    void compose(const FrameBuffer& frame, Game& game, const VirtualClock& clock, const std::string& performance = {})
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
        if (game.landing()) {
            const HudRect hint{ width / 2 - 170, height - 40, width / 2 + 170, height - 12 };
            drawHudLabel(m_canvas, hint, "Rooftop arrival  |  Enter to skip", hudRgb(240, 244, 249));
            return;
        }
        if (const auto* summary = game.summary()) {
            summary->draw(m_canvas, viewport);
            return;
        }
        if (life.alive() && !life.gameOver) {
            drawHud(m_canvas, viewport, game.hud(clock.text(), performance));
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

void saveScreenshot(const Options& options, OpenGLRenderer& renderer, Game& game, VirtualClock clock)
{
    constexpr std::array<bool, SDL_SCANCODE_COUNT> untouched{};
    for (double played = 0.0; played < options.playedSeconds; played += SimulationClock::stepSeconds) {
        clock.advance(SimulationClock::stepSeconds);
        game.advance(untouched.data(), SimulationClock::stepSeconds);
    }
    game.scene().lighting.solarMinute = clock.minuteOfDay();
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
        SDL_SetWindowFullscreen(window(), !fullscreen());
    }

    bool fullscreen() const noexcept { return SDL_GetWindowFlags(window()) & SDL_WINDOW_FULLSCREEN; }

    bool confirmExit() const
    {
        constexpr SDL_MessageBoxButtonData buttons[]{
            { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Keep playing" },
            { 0, 1, "Exit" }
        };
        const SDL_MessageBoxData question{ SDL_MESSAGEBOX_INFORMATION, window(), "Confirm exit",
            "Exit the game?\nUnsaved progress will be lost.", 2, buttons, nullptr };
        int choice = 0;
        return !SDL_ShowMessageBox(&question, &choice) || choice == 1;
    }

    void show(const FrameBuffer& frame, Game& game, const VirtualClock& clock, const std::string& performance)
    {
        m_view->compose(frame, game, clock, performance);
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

// Jumps to the next of morning, noon and sunset. Time keeps running from there.
void nextTimeOfDay(Game& game, VirtualClock& clock)
{
    constexpr std::array hours{ 8.0, 12.0, 18.0 };
    constexpr std::array labels{ "Morning (08:00)", "Noon (12:00)", "Sunset (18:00)" };
    const auto next = std::find_if(hours.begin(), hours.end(),
        [&clock](double hour) { return hour > clock.hours() + 1e-6; });
    const auto choice = next == hours.end() ? 0 : next - hours.begin();
    clock.setHour(hours[choice]);
    game.say(labels[choice]);
}

// Returns true when the key belongs to the mission summary.
bool editSummary(Game& game, SDL_Keycode key)
{
    auto* summary = game.summary();
    if (!summary || !summary->enteringName()) {
        return false;
    }
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        summary->submitName();
    }
    else if (key == SDLK_BACKSPACE) {
        summary->erase();
    }
    else if (key == SDLK_ESCAPE) {
        summary->skipName();
    }
    else {
        return key < SDLK_F1 || key > SDLK_F12; // The letters arrive as text.
    }
    return true;
}

void play(const Options& options, const SceneAssets& assets, Game& game, SdlAudio& audio,
    OpenGLRenderer& renderer, VirtualClock clock)
{
    Presenter presenter(options.width, options.height, options.fullscreen);
    SimulationClock simulation;
    auto previous = SDL_GetTicksNS();
    auto titleTime = previous;
    Uint64 titleFrames = 0;
    bool showPerformance = false;
    std::string performance;
    const auto levelLoaded = [&] {
        renderer.invalidateWorld();
        previous = SDL_GetTicksNS(); // Loading time is not play time.
    };
    for (;;) {
        bool leaving = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                leaving = true;
            }
            if (event.type == SDL_EVENT_TEXT_INPUT && game.summary()) {
                for (const char* character = event.text.text; *character; ++character) {
                    game.summary()->type(*character);
                }
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT
                && game.lifts().panel().visible) {
                if (const auto floor = presenter.floorAt(event)) {
                    game.chooseFloor(*floor);
                }
                continue;
            }
            if (event.type != SDL_EVENT_KEY_DOWN || (event.key.repeat && event.key.key != SDLK_BACKSPACE)) {
                continue;
            }
            const auto key = event.key.key;
            const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER;
            if (editSummary(game, key) || answer(game, key)) {
                continue;
            }
            if (game.landing() && enter) {
                game.skipLanding();
            }
            else if (game.summary() && game.summary()->awaitingRestart() && (key == SDLK_Y || key == SDLK_N)) {
                if (key == SDLK_N) {
                    return;
                }
                game.restart();
                levelLoaded();
            }
            else if (game.life().gameOver && enter) {
                game.restart();
                levelLoaded();
            }
            else if ((event.key.mod & SDL_KMOD_CTRL) && key >= SDLK_1 && key <= SDLK_9) {
                if (key - SDLK_1 < assets.layers().size()) {
                    game.jumpToLevel(assets.layers()[key - SDLK_1]);
                    levelLoaded();
                }
            }
            else if (key == SDLK_M) {
                game.toggleMap();
            }
            else if (key == SDLK_F4) {
                nextTimeOfDay(game, clock);
            }
            else if (key == SDLK_F5 || (key == SDLK_ESCAPE && presenter.fullscreen())) {
                presenter.toggleFullscreen();
            }
            else if (key == SDLK_F6) {
                showPerformance = !showPerformance;
            }
            else if (key == SDLK_F7) {
                game.toggleImmortality();
            }
            else if (key == SDLK_F8) {
                audio.toggleEffects();
                game.say(audio.effectsEnabled() ? "Sound effects on" : "Sound effects off");
            }
            else if (key == SDLK_F9) {
                audio.toggleMusic();
                game.say(audio.musicEnabled() ? "Music on" : "Music off");
            }
            else if (key == SDLK_F10 || key == SDLK_F11) {
                audio.setMusicVolume(audio.musicVolume() + (key == SDLK_F10 ? -5 : 5));
                game.say("Music volume " + std::to_string(audio.musicVolume()) + "%");
            }
            else if (key == SDLK_F12 || key == SDLK_ESCAPE) {
                leaving = true;
            }
        }
        if (leaving) {
            if (presenter.confirmExit()) {
                return;
            }
            previous = SDL_GetTicksNS();
        }

        const auto now = SDL_GetTicksNS();
        const auto steps = simulation.advance(static_cast<double>(now - previous) / SDL_NS_PER_SECOND);
        previous = now;
        const auto* keys = SDL_GetKeyboardState(nullptr);
        for (int step = 0; step < steps; ++step) {
            clock.advance(SimulationClock::stepSeconds);
            if (game.advance(keys, SimulationClock::stepSeconds)) {
                levelLoaded();
                break;
            }
        }
        audio.update();
        const bool typing = game.summary() && game.summary()->enteringName();
        if (typing != SDL_TextInputActive(presenter.window())) {
            typing ? SDL_StartTextInput(presenter.window()) : SDL_StopTextInput(presenter.window());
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
        presenter.show(draw(renderer, game, width, height), game, clock, showPerformance ? performance : std::string());

        ++titleFrames;
        if (now - titleTime >= SDL_NS_PER_SECOND) {
            const auto rate = titleFrames * SDL_NS_PER_SECOND / (now - titleTime);
            performance = "FPS " + std::to_string(rate);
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
        SdlAudio audio;
        Game game(assets, audio, { options.layer, options.intro, options.immortal });
        VirtualClock clock;
        if (options.hour) {
            clock.setHour(*options.hour);
        }
        game.scene().lighting.solarMinute = clock.minuteOfDay();

        OpenGLRenderer renderer(SceneAssets::wallProjectionScale);
        renderer.setAntialiasing(options.samples);
        std::cout << "OpenGL " << renderer.driverDescription() << std::endl;
        if (options.screenshot.empty()) {
            play(options, assets, game, audio, renderer, clock);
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
