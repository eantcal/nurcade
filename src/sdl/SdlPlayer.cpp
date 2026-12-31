// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

// The Linux player. Speech and captures still live in the Windows player.

#include "AboutText.h"
#include "FrameBuffer.h"
#include "Game.h"
#include "GameInfo.h"
#include "JsonFields.h"
#include "Language.h"
#include "MenuBar.h"
#include "OpenGLRenderer.h"
#include "PauseMenu.h"
#include "PlayerWindow.h"
#include "RenderSceneView.h"
#include "SavedGame.h"
#include "SceneAssets.h"
#include "SdlAudio.h"
#include "SimulationClock.h"
#include "TextureLoader.h"
#include "TitleScreen.h"
#include "CampaignMap.h"
#include "VirtualClock.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Options {
    std::string world = "res/worlds/demo_embedded/demo.world.json"; // Or a game.json.
    bool worldGiven = false;
    std::optional<Difficulty> difficulty; // A finished game starts at once with it.
    std::string layer;
    std::string screenshot;
    std::optional<double> hour;
    std::optional<Language> language; // Otherwise the one chosen before, or the one of the system.
    int width = 1280;
    int height = 720;
    bool fast = false;
    bool fullscreen = false;
    bool developer = false; // Shows the Game and Level menus.
    bool immortal = false; // Only for developers.
    bool intro = true;
    bool resume = false; // The saved game.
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
        else if (argument == "--dev") {
            options.developer = true;
        }
        else if (argument == "--immortal") {
            options.immortal = true;
        }
        else if (argument == "--skip-intro") {
            options.intro = false;
        }
        else if (const auto code = value("--language=")) {
            options.language = languageFromCode(*code);
            if (!options.language) {
                throw std::invalid_argument("Use --language=en or --language=it.");
            }
        }
        else if (const auto code = value("--difficulty=")) {
            options.difficulty = difficultyFromCode(*code);
            if (!options.difficulty) {
                throw std::invalid_argument("Use --difficulty=tourist, recruit, commander, veteran or no-way-back.");
            }
        }
        else if (argument == "--continue") {
            options.resume = true;
        }
        else if (argument == "--quality=fast") {
            options.fast = true;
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
                + "\nUsage: nuRCADEPlayer [world.json | game.json | --continue] [--layer=id] [--hour=8.5] [--size=1280x720]"
                  " [--fullscreen] [--dev [--immortal]] [--skip-intro] [--quality=fast]"
                  " [--language=en|it] [--difficulty=commander]"
                  " [--screenshot=file.bmp [--after=seconds]]");
        }
        else {
            options.world = argument;
            options.worldGiven = true;
        }
    }
    return options;
}

// Of the desktop, such as "it".
std::string systemLocale()
{
    int count = 0;
    const std::unique_ptr<SDL_Locale*, decltype(&SDL_free)> locales(SDL_GetPreferredLocales(&count), &SDL_free);
    return locales && count > 0 ? locales.get()[0]->language : std::string();
}

void chooseLanguage(Language choice)
{
    setLanguage(choice);
    writeLanguage(playerDataFile({}), choice);
}

std::shared_ptr<Texture> pictureFrom(const std::filesystem::path& file)
{
    return file.empty() ? nullptr : loadTextureFromFile(file.string(), 0, 0);
}

// The painter of a picture without a window.
struct Screenshot {
    Screenshot(int width, int height)
        : surface(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_XRGB8888), &SDL_DestroySurface)
    {
        checkSdl(surface != nullptr, "Could not create the screenshot");
        painter.reset(SDL_CreateSoftwareRenderer(surface.get()));
        checkSdl(painter != nullptr, "Could not draw the screenshot");
    }

    void save(const std::string& file)
    {
        checkSdl(SDL_RenderPresent(painter.get()) && SDL_SaveBMP(surface.get(), file.c_str()),
            "Could not save the screenshot");
    }

    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> painter{ nullptr, &SDL_DestroyRenderer };
};

void saveTitleScreenshot(const Options& options, const GameInfo& info)
{
    Screenshot picture(options.width, options.height);
    SdlHudCanvas canvas(picture.painter.get());
    TitleScreen title;
    loadWorldTexts(info.directory);
    title.open(info, pictureFrom(info.background), {}, pictureFrom(info.logo));
    title.draw(canvas, { 0, 0, options.width, options.height }, {});
    picture.save(options.screenshot);
}

const FrameBuffer& draw(OpenGLRenderer& renderer, Game& game, int width, int height)
{
    return renderer.render(game.view(), width, height, game.scene().lighting, OpenGLProjection::Panoramic);
}

void saveScreenshot(const Options& options, OpenGLRenderer& renderer, Game& game, VirtualClock clock)
{
    constexpr std::array<bool, SDL_SCANCODE_COUNT> untouched{};
    for (double played = 0.0; played < options.playedSeconds; played += SimulationClock::stepSeconds) {
        clock.advance(SimulationClock::stepSeconds);
        game.advance(untouched.data(), SimulationClock::stepSeconds);
    }
    game.scene().lighting.solarMinute = clock.minuteOfDay();
    Screenshot picture(options.width, options.height);
    GameView view(picture.painter.get());
    view.compose(draw(renderer, game, options.width, options.height),
        { 0, 0, options.width, options.height }, game, clock);
    picture.save(options.screenshot);
}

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

int samplesFor(bool fast) noexcept
{
    return fast ? 1 : 4;
}

// The fast quality renders at most 1920x1080 pixels.
SDL_Point frameSize(const HudRect& area, bool fast)
{
    const auto scale = fast ? std::min({ 1.0, 1920.0 / area.width(), 1080.0 / area.height() }) : 1.0;
    return { std::max(1, static_cast<int>(std::lround(area.width() * scale))),
        std::max(1, static_cast<int>(std::lround(area.height() * scale))) };
}

// A world and the game in progress on it.
struct Session {
    Session(const std::string& world, SdlAudio& audio, const Game::Settings& settings)
        : assets(world)
        , game(assets, audio, settings)
    {
    }

    SceneAssets assets;
    Game game;
};

// A world after a long journey says when it begins.
void startHour(Session& session, VirtualClock& clock)
{
    if (const auto hour = readJsonDouble(session.assets.world(), "startHour", -1.0); hour >= 0.0) {
        clock.setHour(hour);
    }
}

// The interactive player: window, menus, keys and the main loop.
class PlayerApp {
public:
    // A finished game without a session starts on its title screen.
    PlayerApp(const Options& options, const std::optional<GameInfo>& info, std::unique_ptr<Session> session,
        SdlAudio& audio, OpenGLRenderer& renderer, const VirtualClock& clock)
        : m_info(info)
        , m_session(std::move(session))
        , m_window(options.width, options.height, options.fullscreen, info ? info->title : std::string())
        , m_audio(audio)
        , m_renderer(renderer)
        , m_clock(clock)
        , m_developer(options.developer)
        , m_fast(options.fast)
    {
        if (!m_session) {
            openTitle();
        }
    }

    void run();

private:
    Game& game() noexcept { return m_session->game; }

    void openTitle(); // Drops the game in progress.
    void handleTitle(const SDL_Event& event);
    void answerTitle(TitleScreen::Action action);
    // The map between the missions, and then what the player goes on to. Without a map, straight on.
    void showMap(std::optional<std::size_t> completed, std::function<void()> after);
    void handleMap(const SDL_Event& event);
    void playMap();

    void handle(const SDL_Event& event);
    void handleClick(HudPoint point);
    bool handleMenuKey(const SDL_KeyboardEvent& event); // True when the menus take the key.
    void handleKey(const SDL_KeyboardEvent& event);

    std::vector<Menu> menus();
    Menu fileMenu();
    Menu audioMenu();
    Menu viewMenu();
    Menu gameMenu();
    Menu levelMenu();

    void chooseWorld();
    // Returns false when the world cannot be loaded.
    bool openWorld(const std::string& file, const CampaignProgress& campaign = {},
        std::optional<Difficulty> difficulty = {});
    void openStoryWorld(const std::string& name, const CampaignProgress& campaign = {}); // Next to this one.
    void jumpToLevel(const std::string& layer);
    void restart();
    void levelLoaded();
    void pause();
    void pressPause(PauseMenu::Key key);
    void saveGame();
    void loadGame();
    void toggleEffects();
    void toggleMusic();
    void setMusicVolume(int percent);
    void setFast(bool fast);
    void nextTimeOfDay();
    void showInformation();

    void simulate();
    void show();
    void measure();

    const std::optional<GameInfo> m_info; // Of a finished game.
    std::unique_ptr<Session> m_session; // Empty before the first game.
    PlayerWindow m_window; // Its pictures belong to the session.
    SdlAudio& m_audio;
    OpenGLRenderer& m_renderer;
    VirtualClock m_clock;
    SimulationClock m_simulation;
    Uint64 m_previous = SDL_GetTicksNS();

    const bool m_developer;
    bool m_fast;
    const Uint32 m_fileChosen = SDL_RegisterEvents(1); // Sent by the file dialog, with the name or the error.
    PauseMenu m_pause;
    TitleScreen m_title;
    CampaignMap m_map;
    std::function<void()> m_afterMap;
    bool m_choosingFile = false;
    bool m_altAlone = false; // Alt is down and nothing else has been pressed.
    bool m_leaving = false; // Waits for a confirmation.
    bool m_finished = false;

    bool m_showPerformance = false;
    std::string m_performance;
    Uint64 m_measured = m_previous;
    Uint64 m_frames = 0;
};

void PlayerApp::levelLoaded()
{
    m_renderer.invalidateWorld();
    m_previous = SDL_GetTicksNS(); // Loading time is not play time.
}

void PlayerApp::jumpToLevel(const std::string& layer)
{
    game().jumpToLevel(layer);
    levelLoaded();
}

void PlayerApp::restart()
{
    if (const auto first = game().mission().plan().firstWorld; !first.empty()) {
        openStoryWorld(first);
        return;
    }
    game().restart();
    levelLoaded();
}

void PlayerApp::pause()
{
    if (game().summary()) {
        return; // The game is over.
    }
    std::string label;
    try {
        if (const auto saved = readSavedGame(savedGameFile())) {
            label = saved->label;
        }
        m_pause.open(label, m_info.has_value());
    }
    catch (const std::exception& error) {
        m_pause.open({}, m_info.has_value());
        m_pause.failed(error.what());
    }
}

void PlayerApp::pressPause(PauseMenu::Key key)
{
    switch (m_pause.press(key)) {
    case PauseMenu::Action::None:
        break;
    case PauseMenu::Action::Save:
        saveGame();
        break;
    case PauseMenu::Action::Load:
        loadGame();
        break;
    case PauseMenu::Action::Title:
        openTitle();
        break;
    }
}

void PlayerApp::saveGame()
{
    if (const auto refusal = game().savingRefusal(); !refusal.empty()) {
        m_pause.failed(refusal);
        return;
    }
    try {
        const auto saved = game().save(m_clock.hours());
        writeSavedGame(savedGameFile(), saved);
        m_pause.saved(saved.label);
    }
    catch (const std::exception& error) {
        m_pause.failed(error.what());
    }
}

void PlayerApp::loadGame()
{
    try {
        const auto saved = readSavedGame(savedGameFile());
        if (!saved) {
            throw std::runtime_error("There is no saved game yet.");
        }
        const auto world = saved->findWorld(
            m_session ? std::filesystem::path(m_session->assets.directory()) : m_info->firstWorld.parent_path());
        m_window.showLoading(world.filename().string());
        // The game in progress goes on when the saved one cannot be loaded.
        auto opened = std::make_unique<Session>(world.string(), m_audio,
            Game::Settings{ .immortal = m_session && game().life().immortal, .saved = &*saved });
        if (m_session) {
            game().skipLanding();
        }
        m_window.forgetImages();
        m_session = std::move(opened);
        m_clock.setHour(saved->hour);
        m_pause.close();
        m_title.close();
    }
    catch (const std::exception& error) {
        m_pause.failed(error.what());
        m_title.failed(error.what());
    }
    levelLoaded();
}

void PlayerApp::chooseWorld()
{
    static constexpr SDL_DialogFileFilter filters[]{ { "nuRCADE world", "json" }, { "All files", "*" } };
    static Uint32 answerType = 0;
    answerType = m_fileChosen;
    m_choosingFile = true;
    // The answer comes later, perhaps from another thread.
    SDL_ShowOpenFileDialog([](void*, const char* const* files, int) {
        SDL_Event answer{};
        answer.type = answerType;
        answer.user.code = files ? 0 : 1;
        answer.user.data1 = !files ? SDL_strdup(SDL_GetError()) : *files ? SDL_strdup(*files) : nullptr;
        SDL_PushEvent(&answer);
    }, nullptr, m_window.handle(), filters, static_cast<int>(std::size(filters)), nullptr, false);
}

void PlayerApp::openStoryWorld(const std::string& name, const CampaignProgress& campaign)
{
    openWorld((std::filesystem::path(m_session->assets.worldFile()).parent_path() / name).string(), campaign);
}

bool PlayerApp::openWorld(const std::string& file, const CampaignProgress& campaign, std::optional<Difficulty> difficulty)
{
    m_window.showLoading(std::filesystem::path(file).filename().string());
    bool loaded = false;
    try {
        // The game in progress goes on when the new world cannot be loaded.
        auto opened = std::make_unique<Session>(file, m_audio, Game::Settings{
            .immortal = m_session && game().life().immortal,
            .difficulty = difficulty.value_or(m_session ? game().difficulty() : Difficulty::Commander),
            .campaign = campaign });
        if (m_session) {
            game().skipLanding();
        }
        m_window.forgetImages();
        m_session = std::move(opened);
        m_pause.close();
        if (campaign.seconds == 0.0) {
            m_clock.reset(); // The time of day goes on inside a story.
        }
        startHour(*m_session, m_clock);
        loaded = true;
    }
    catch (const std::exception& error) {
        m_window.tell("Open project", error.what(), true);
    }
    levelLoaded();
    return loaded;
}

void PlayerApp::openTitle()
{
    if (m_session) {
        game().skipLanding();
        m_window.forgetImages();
        m_audio.playMusic({}, false, 0);
        m_session.reset();
    }
    m_pause.close();
    std::string label;
    std::string problem;
    try {
        if (const auto saved = readSavedGame(savedGameFile())) {
            label = saved->label;
        }
    }
    catch (const std::exception& error) {
        problem = error.what();
    }
    loadWorldTexts(m_info->directory);
    m_title.open(*m_info, pictureFrom(m_info->background), label, pictureFrom(m_info->logo));
    m_title.failed(problem);
}

void PlayerApp::answerTitle(TitleScreen::Action action)
{
    switch (action) {
    case TitleScreen::Action::None:
        break;
    case TitleScreen::Action::Continue:
        loadGame();
        break;
    case TitleScreen::Action::NewGame:
        showMap(missionsBefore(*m_info, m_info->firstWorld), [this] {
            if (openWorld(m_info->firstWorld.string(), {}, m_title.difficulty())) {
                m_title.close();
            }
        });
        break;
    case TitleScreen::Action::Language:
        chooseLanguage(language() == Language::Italian ? Language::English : Language::Italian);
        break;
    case TitleScreen::Action::Fullscreen:
        m_window.toggleFullscreen();
        break;
    case TitleScreen::Action::Music:
        m_audio.toggleMusic();
        break;
    case TitleScreen::Action::Effects:
        m_audio.toggleEffects();
        break;
    case TitleScreen::Action::Quit:
        m_finished = true;
        break;
    }
}

void PlayerApp::showMap(std::optional<std::size_t> completed, std::function<void()> after)
{
    if (!completed || m_info->places.empty()) {
        after();
        return;
    }
    loadWorldTexts(m_info->directory);
    m_window.forgetImages();
    m_map.open(*m_info, m_info->map.empty() ? nullptr : loadTextureFromFile(m_info->map.string(), 0, 0), *completed);
    m_afterMap = std::move(after);
    m_previous = SDL_GetTicksNS();
}

void PlayerApp::handleMap(const SDL_Event& event)
{
    const bool enter = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat
        && (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER);
    if (enter || (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT)) {
        if (m_map.press()) {
            m_map.close();
            std::exchange(m_afterMap, {})();
        }
    }
    else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F5) {
        m_window.toggleFullscreen();
    }
    else if (event.type == SDL_EVENT_QUIT) {
        m_leaving = true;
    }
}

void PlayerApp::playMap()
{
    const auto now = SDL_GetTicksNS();
    const auto elapsed = static_cast<double>(now - std::exchange(m_previous, now)) / SDL_NS_PER_SECOND;
    if (m_map.advance(std::min(elapsed, 0.1)) == CampaignMap::Event::Shot && !m_info->mapShot.empty()) {
        m_audio.playEffect(m_info->mapShot.string(), 100);
    }
    m_audio.update();
    m_window.showMap(m_map);
}

void PlayerApp::handleTitle(const SDL_Event& event)
{
    switch (event.type) {
    case SDL_EVENT_QUIT:
        m_finished = true;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        m_title.pointAt(m_window.pointOf(event));
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            answerTitle(m_title.click(m_window.pointOf(event)));
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        switch (event.key.key) {
        case SDLK_UP:
        case SDLK_W:
            m_title.press(TitleScreen::Key::Up);
            break;
        case SDLK_DOWN:
        case SDLK_S:
            m_title.press(TitleScreen::Key::Down);
            break;
        case SDLK_ESCAPE:
            m_title.press(TitleScreen::Key::Escape);
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if (!event.key.repeat) {
                answerTitle(m_title.press(TitleScreen::Key::Enter));
            }
            break;
        case SDLK_F5:
            m_window.toggleFullscreen();
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

void PlayerApp::toggleEffects()
{
    m_audio.toggleEffects();
    game().say(m_audio.effectsEnabled() ? "Sound effects on" : "Sound effects off");
}

void PlayerApp::toggleMusic()
{
    m_audio.toggleMusic();
    game().say(m_audio.musicEnabled() ? "Music on" : "Music off");
}

void PlayerApp::setMusicVolume(int percent)
{
    m_audio.setMusicVolume(percent);
    game().say("Music volume " + std::to_string(m_audio.musicVolume()) + "%");
}

void PlayerApp::setFast(bool fast)
{
    m_fast = fast;
    m_renderer.setAntialiasing(samplesFor(fast));
    m_renderer.setAmbientOcclusion(!fast);
}

// Jumps to the next of morning, noon and sunset. Time keeps running from there.
void PlayerApp::nextTimeOfDay()
{
    constexpr std::array hours{ 8.0, 12.0, 18.0, VirtualClock::startHour };
    constexpr std::array labels{ "Morning (08:00)", "Noon (12:00)", "Sunset (18:00)", "Dusk (19:30)" };
    const auto next = std::find_if(hours.begin(), hours.end(),
        [this](double hour) { return hour > m_clock.hours() + 1e-6; });
    const auto choice = next == hours.end() ? 0 : next - hours.begin();
    m_clock.setHour(hours[choice]);
    game().say(labels[choice]);
}

void PlayerApp::showInformation()
{
    const auto area = m_window.gameArea();
    const auto frame = frameSize(area, m_fast);
    const auto size = [](int width, int height) { return std::to_string(width) + " x " + std::to_string(height); };
    m_window.tell("nuRCADE Player", "World: " + m_session->assets.worldFile()
        + "\nLevel: " + game().lifts().displayName(game().currentLayer())
        + "\nView: " + size(area.width(), area.height())
        + "\nRendered at: " + size(frame.x, frame.y)
        + "\nOpenGL: " + m_renderer.driverDescription());
}

Menu PlayerApp::fileMenu()
{
    const bool playing = !game().summary();
    return { "File", {
        { "Open project...", "", [this] { chooseWorld(); } },
        {},
        { "Pause", "P", [this] { m_pause.isOpen() ? m_pause.close() : pause(); }, m_pause.isOpen(), playing },
        { "Save game", "P, S", [this] { pause(); pressPause(PauseMenu::Key::Save); }, false, playing },
        { "Load saved game", "P, L", [this] { pause(); pressPause(PauseMenu::Key::Load); }, false, playing },
        {},
        { "Information", "", [this] { showInformation(); } },
        { "About", "", [this] { m_window.tell("About nuRCADE Player", kAboutText); } },
        {},
        { "Exit", "F12", [this] { m_leaving = true; } }
    } };
}

Menu PlayerApp::audioMenu()
{
    const bool music = m_audio.hasMusic();
    const auto volume = m_audio.musicVolume();
    return { "Audio", {
        { "Background music", "F9", [this] { toggleMusic(); }, m_audio.musicEnabled() },
        { "Sound effects", "F8", [this] { toggleEffects(); }, m_audio.effectsEnabled() },
        {},
        { "Volume down", "F10", [this, volume] { setMusicVolume(volume - 5); }, false, music },
        { "Volume up (" + std::to_string(volume) + "%)", "F11",
            [this, volume] { setMusicVolume(volume + 5); }, false, music },
        { "Reset volume", "", [this] { setMusicVolume(game().scene().music.volumePercent); }, false, music }
    } };
}

Menu PlayerApp::viewMenu()
{
    const bool windowed = !m_window.fullscreen();
    Menu menu{ "View", {
        { "Fullscreen", "F5", [this] { m_window.toggleFullscreen(); }, !windowed },
        { "Performance", "F6", [this] { m_showPerformance = !m_showPerformance; }, m_showPerformance },
        {},
        { "High quality (display resolution)", "", [this] { setFast(false); }, !m_fast },
        { "Fast quality (up to 1080p)", "", [this] { setFast(true); }, m_fast },
        {}
    } };
    for (const int percent : { 75, 90, 100, 125, 150, 200 }) {
        const auto scale = percent / 100.0;
        menu.items.push_back({ "Window " + std::to_string(percent) + "%", "",
            [this, scale] { m_window.setScale(scale); }, m_window.hasScale(scale), windowed });
    }
    menu.items.push_back({ "Fit to screen", "", [this] { m_window.maximize(); },
        windowed && m_window.maximized(), windowed });
    if (!hasTranslation()) {
        return menu;
    }
    menu.items.emplace_back();
    // Each one in its own language, so that everybody finds theirs.
    for (const auto& [choice, name] : { std::pair{ Language::English, "English" }, std::pair{ Language::Italian, "Italiano" } }) {
        menu.items.push_back({ name, "", [choice] { chooseLanguage(choice); }, language() == choice });
    }
    return menu;
}

Menu PlayerApp::gameMenu()
{
    return { "Game", {
        { "Immortal player", "F7", [this] { game().toggleImmortality(); }, game().life().immortal },
        {},
        { "Enable all keys", "", [this] { game().giveAllKeys(); } },
        { "Enable all weapons", "", [this] { game().giveAllWeapons(); } },
        { "Refill ammo", "", [this] { game().refillAmmo(); } },
        { "Refill energy", "", [this] { game().refillEnergy(); } }
    } };
}

Menu PlayerApp::levelMenu()
{
    Menu menu{ "Level", {} };
    const auto& layers = m_session->assets.layers();
    for (std::size_t index = 0; index < layers.size(); ++index) {
        menu.items.push_back({ game().lifts().displayName(layers[index]),
            index < 9 ? "Ctrl+" + std::to_string(index + 1) : std::string(),
            [this, layer = layers[index]] { jumpToLevel(layer); }, layers[index] == game().currentLayer() });
    }
    return menu;
}

std::vector<Menu> PlayerApp::menus()
{
    std::vector<Menu> menus{ fileMenu(), audioMenu(), viewMenu() };
    if (m_developer) {
        menus.push_back(gameMenu());
        if (!m_session->assets.layers().empty()) {
            menus.push_back(levelMenu());
        }
    }
    return menus;
}

void PlayerApp::handle(const SDL_Event& event)
{
    if (event.type == m_fileChosen) {
        const std::unique_ptr<char, decltype(&SDL_free)> text(static_cast<char*>(event.user.data1), &SDL_free);
        m_choosingFile = false;
        if (event.user.code != 0) {
            m_window.tell("Open project", "The file dialog is not available: " + std::string(text ? text.get() : "")
                + "\n\nInstall zenity, or start the player with the path of the world.", true);
            m_previous = SDL_GetTicksNS();
        }
        else if (text) {
            openWorld(text.get());
        }
        return;
    }
    switch (event.type) {
    case SDL_EVENT_QUIT:
        m_leaving = true;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_altAlone = false;
        break;
    case SDL_EVENT_TEXT_INPUT:
        if (game().summary() && !m_window.menus().isOpen()) {
            for (const char* character = event.text.text; *character; ++character) {
                game().summary()->type(*character);
            }
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        m_window.menus().pointAt(m_window.pointOf(event));
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        m_altAlone = false;
        if (event.button.button == SDL_BUTTON_LEFT) {
            handleClick(m_window.pointOf(event));
        }
        break;
    case SDL_EVENT_KEY_UP:
        if (m_window.hasMenus() && event.key.key == SDLK_LALT && std::exchange(m_altAlone, false)) {
            auto& bar = m_window.menus();
            bar.isOpen() ? bar.close() : bar.open();
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        if (!(m_window.hasMenus() && handleMenuKey(event.key)) && (!event.key.repeat || event.key.key == SDLK_BACKSPACE)) {
            handleKey(event.key);
        }
        break;
    default:
        break;
    }
}

void PlayerApp::handleClick(HudPoint point)
{
    if (m_window.menusVisible() && m_window.menus().click(point)) {
        return;
    }
    if (game().lifts().panel().visible && !m_pause.isOpen()) {
        if (const auto floor = m_window.floorAt(point)) {
            game().chooseFloor(*floor);
        }
    }
}

bool PlayerApp::handleMenuKey(const SDL_KeyboardEvent& event)
{
    auto& bar = m_window.menus();
    const auto key = event.key;
    if (key == SDLK_LALT) {
        m_altAlone = m_altAlone || !event.repeat;
        return true;
    }
    m_altAlone = false;
    if ((event.mod & SDL_KMOD_LALT) && key >= SDLK_A && key <= SDLK_Z && bar.open(static_cast<char>(key))) {
        return true;
    }
    if (!bar.isOpen()) {
        return false;
    }
    switch (key) {
    case SDLK_LEFT:
        bar.press(MenuBar::Key::Left);
        return true;
    case SDLK_RIGHT:
        bar.press(MenuBar::Key::Right);
        return true;
    case SDLK_UP:
        bar.press(MenuBar::Key::Up);
        return true;
    case SDLK_DOWN:
        bar.press(MenuBar::Key::Down);
        return true;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        bar.press(MenuBar::Key::Enter);
        return true;
    case SDLK_ESCAPE:
        bar.press(MenuBar::Key::Escape);
        return true;
    default:
        break;
    }
    if (key < SDLK_F1 || key > SDLK_F12) {
        return true; // The game waits while a menu is open.
    }
    bar.close();
    return false;
}

void PlayerApp::handleKey(const SDL_KeyboardEvent& event)
{
    const auto key = event.key;
    const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER;
    if (m_pause.isOpen() && (key < SDLK_F1 || key > SDLK_F12)) {
        if (key == SDLK_P || key == SDLK_S || key == SDLK_L || key == SDLK_Q || enter || key == SDLK_ESCAPE) {
            pressPause(key == SDLK_P ? PauseMenu::Key::Pause : key == SDLK_S ? PauseMenu::Key::Save
                : key == SDLK_L ? PauseMenu::Key::Load : key == SDLK_Q ? PauseMenu::Key::Title : enter ? PauseMenu::Key::Enter : PauseMenu::Key::Escape);
        }
        return;
    }
    if (editSummary(game(), key) || answer(game(), key)) {
        return;
    }
    if (key == SDLK_P) {
        pause();
        return;
    }
    if (game().landing() && enter) {
        game().skipLanding();
    }
    else if (game().briefing() && enter) {
        game().endBriefing();
    }
    else if (game().summary() && game().summary()->awaitingNextWorld() && enter) {
        const auto goOn = [this] { openStoryWorld(game().mission().plan().nextWorld, game().campaign()); };
        m_info ? showMap(missionsBefore(*m_info, game().mission().plan().nextWorld), goOn) : goOn();
    }
    else if (key == SDLK_TAB) {
        game().toggleMissionStatus();
    }
    else if (game().summary() && game().summary()->awaitingRestart() && (key == SDLK_Y || key == SDLK_N)) {
        if (key == SDLK_N && m_info) {
            showMap(m_info->places.size(), [this] { openTitle(); });
        }
        else if (key == SDLK_N) {
            m_finished = true;
        }
        else {
            restart();
        }
    }
    else if (game().life().gameOver && enter) {
        restart();
    }
    else if (m_developer && (event.mod & SDL_KMOD_CTRL) && key >= SDLK_1 && key <= SDLK_9) {
        if (const auto& layers = m_session->assets.layers(); key - SDLK_1 < layers.size()) {
            jumpToLevel(layers[key - SDLK_1]);
        }
    }
    else if (key == SDLK_M) {
        game().toggleMap();
    }
    else if (key == SDLK_F) {
        game().switchFlashlight();
    }
    else if (key == SDLK_F4) {
        nextTimeOfDay();
    }
    else if (key == SDLK_F5 || (key == SDLK_ESCAPE && m_window.fullscreen())) {
        m_window.toggleFullscreen();
    }
    else if (key == SDLK_F6) {
        m_showPerformance = !m_showPerformance;
    }
    else if (m_developer && key == SDLK_F7) {
        game().toggleImmortality();
    }
    else if (key == SDLK_F8) {
        toggleEffects();
    }
    else if (key == SDLK_F9) {
        toggleMusic();
    }
    else if (key == SDLK_F10 || key == SDLK_F11) {
        setMusicVolume(m_audio.musicVolume() + (key == SDLK_F10 ? -5 : 5));
    }
    else if (key == SDLK_F12 || key == SDLK_ESCAPE) {
        m_leaving = true;
    }
}

void PlayerApp::simulate()
{
    const auto now = SDL_GetTicksNS();
    const auto elapsed = static_cast<double>(now - m_previous) / SDL_NS_PER_SECOND;
    m_previous = now;
    if (m_window.menus().isOpen() || m_choosingFile || m_pause.isOpen()) {
        return;
    }
    const auto steps = m_simulation.advance(elapsed);
    const auto* keys = SDL_GetKeyboardState(nullptr);
    for (int step = 0; step < steps; ++step) {
        m_clock.advance(SimulationClock::stepSeconds);
        if (game().advance(keys, SimulationClock::stepSeconds)) {
            levelLoaded();
            break;
        }
    }
}

void PlayerApp::show()
{
    const auto area = m_window.gameArea();
    if (area.width() == 0) {
        SDL_Delay(50);
        return;
    }
    game().scene().lighting.solarMinute = m_clock.minuteOfDay();
    const auto size = frameSize(area, m_fast);
    m_window.menus().update(menus());
    m_window.show(draw(m_renderer, game(), size.x, size.y), game(), m_clock,
        m_showPerformance ? m_performance : std::string(), m_pause);
    measure();
}

void PlayerApp::measure()
{
    ++m_frames;
    const auto now = SDL_GetTicksNS();
    if (now - m_measured < SDL_NS_PER_SECOND) {
        return;
    }
    const auto rate = std::to_string(m_frames * SDL_NS_PER_SECOND / (now - m_measured));
    m_performance = "FPS " + rate;
    SDL_SetWindowTitle(m_window.handle(), m_info ? m_info->title.c_str() : ("nuRCADE Player - " + game().currentLayer() + " - " + m_clock.text()
        + " - " + rate + " fps").c_str());
    m_measured = now;
    m_frames = 0;
}

void PlayerApp::run()
{
    while (!m_finished) {
        SDL_Event event;
        while (!m_finished && SDL_PollEvent(&event)) {
            m_map.isOpen() ? handleMap(event) : m_title.isOpen() ? handleTitle(event) : handle(event);
        }
        if (std::exchange(m_leaving, false)) {
            m_finished = m_window.confirmExit();
            m_previous = SDL_GetTicksNS();
        }
        if (m_finished) {
            return;
        }
        if (m_map.isOpen()) {
            playMap();
            continue;
        }
        if (m_title.isOpen()) {
            m_audio.update();
            m_window.showTitle(m_title, m_audio.musicEnabled(), m_audio.effectsEnabled());
            continue;
        }
        simulate();
        m_audio.update();
        const bool typing = game().summary() && game().summary()->enteringName();
        if (typing != SDL_TextInputActive(m_window.handle())) {
            typing ? SDL_StartTextInput(m_window.handle()) : SDL_StopTextInput(m_window.handle());
        }
        show();
    }
}

} // namespace

int main(int argc, char* argv[])
{
    int status = 0;
    try {
        auto options = parseOptions(argc, argv);
        std::optional<GameInfo> info;
        if (!options.worldGiven) {
            const auto* folder = SDL_GetBasePath();
            if (const auto file = std::filesystem::path(folder ? folder : "") / "game.json"; std::filesystem::exists(file)) {
                options.world = file.string();
            }
        }
        if (isGameFile(options.world)) {
            info = readGameInfo(options.world);
            useFonts(*info);
            loadWorldTexts(info->directory);
            options.world = info->firstWorld.string();
            setPlayerDataFolder(info->saves);
        }
        std::optional<SavedGame> saved;
        if (options.resume) {
            saved = readSavedGame(savedGameFile());
            if (!saved) {
                throw std::runtime_error("There is no saved game yet.");
            }
            options.world = saved->findWorld(info ? info->firstWorld.parent_path() : std::filesystem::path()).string();
        }
        checkSdl(SDL_Init(SDL_INIT_VIDEO), "Could not start SDL");
        setLanguage(options.language.value_or(readLanguage(playerDataFile({}), systemLocale())));
        const bool titleFirst = info && !options.resume && !options.difficulty && options.layer.empty();
        if (titleFirst && !options.screenshot.empty()) {
            saveTitleScreenshot(options, *info);
            SDL_Quit();
            return 0;
        }
        SdlAudio audio;
        std::unique_ptr<Session> session;
        if (!titleFirst) {
            std::cout << "Loading " << options.world << "..." << std::endl;
            session = std::make_unique<Session>(options.world, audio, Game::Settings{
                .layer = options.layer,
                .intro = options.intro,
                .immortal = options.developer && options.immortal,
                .difficulty = options.difficulty.value_or(Difficulty::Commander),
                .saved = saved ? &*saved : nullptr });
        }
        VirtualClock clock;
        if (options.hour) {
            clock.setHour(*options.hour);
        }
        else if (saved) {
            clock.setHour(saved->hour);
        }
        else if (session) {
            startHour(*session, clock);
        }
        if (session) {
            session->game.scene().lighting.solarMinute = clock.minuteOfDay();
        }

        OpenGLRenderer renderer(SceneAssets::wallProjectionScale);
        renderer.setAntialiasing(samplesFor(options.fast));
        renderer.setAmbientOcclusion(!options.fast);
        std::cout << "OpenGL " << renderer.driverDescription() << std::endl;
        if (options.screenshot.empty()) {
            PlayerApp(options, info, std::move(session), audio, renderer, clock).run();
        }
        else {
            saveScreenshot(options, renderer, session->game, clock);
        }
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE Player: " << error.what() << '\n';
        status = 1;
    }
    SDL_Quit();
    return status;
}
