// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.  
// Licensed under the MIT License. 
// See COPYING file in the project root for full license information.


/* -------------------------------------------------------------------------- */

#define _CRT_SECURE_NO_DEPRECATE

#include <windows.h>
#include "DdxDevice.h"

#include <memory>
#include <string>
#include <type_traits>
#include <vector>


/* -------------------------------------------------------------------------- */

using namespace std;


/* -------------------------------------------------------------------------- */

static void DbgTrace(HWND hWnd, LPCTSTR szError, ...);
static HRESULT InitInstance(HINSTANCE hInstance, int nCmdShow, bool fullscreen);


/* -------------------------------------------------------------------------- */

#include <stdio.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <stop_token>
#include <string_view>
#include <utility>
#include <tuple>
#include <nlohmann/json.hpp>
#include "nuRCADE-resource.h"
#include "AboutText.h"
#include "ActorSounds.h"
#include "ActorSystem.h"
#include "Arsenal.h"
#include "AssetPath.h"
#include "AudioMixer.h"
#include "Campaign.h"
#include "Cheats.h"
#include "Checkpoint.h"
#include "Combat.h"
#include "Companion.h"
#include "EventText.h"
#include "Footing.h"
#include "Footsteps.h"
#include "Guide.h"
#include "Hud.h"
#include "GdiHudCanvas.h"
#include "GdiHologramTools.h"
#include "JsonFields.h"
#include "LandingIntro.h"
#include "Lifts.h"
#include "LoadingScreen.h"
#include "Mission.h"
#include "Language.h"
#include "WideText.h"
#include "MissionPanel.h"
#include "MissionSummary.h"
#include "PauseMenu.h"
#include "TitleScreen.h"
#include "CampaignMap.h"
#include "GameInfo.h"
#include "Pickups.h"
#include "SavedGame.h"
#include "AudioSession.h"
#include "BackgroundMusicPlayer.h"
#include "SimulationClock.h"
#include "VirtualClock.h"
#include "Player.h"
#include "PlayerLife.h"
#include "RaycastEngine.h"
#include "RenderSceneView.h"
#include "SceneLoader.h"
#include "SoundEffectPlayer.h"
#include "SpriteCollection.h"
#include "SpriteLooks.h"
#include "TextCompare.h"
#include "TextToSpeechPlayer.h"
#include "D2dPresenter.h"
#include "OpenGLRenderer.h"
#include "WinFramePresenter.h"
#include "PlayerBrand.h"
#include "PlayerCapture.h"
#include "WinTextureLoader.h"
#include "ViewTilt.h"
#include "ViewWeapon.h"
#include "WorldJsonLoader.h"

/* -------------------------------------------------------------------------- */

#define CELL_SIZE    512
#define VISUAL_DEGREE 60 

#define KEYBSTEP  10
#define KEYBALPHA  4

// Progressive player turn (Left/Right arrows): the turn rate ramps from a base value up
// to a capped maximum the longer the key is held, then resets on release or direction
// change. Rates are expressed in degrees per second (converted to the engine's angle
// units via Player::deg360()) so the turning feel is independent of the frame rate.
//
// These are the built-in fallbacks; a world can override them via its "playerTurn" JSON
// object (editable in NuRcade.Editor), read into WorldMap by WorldJsonLoader.
static constexpr double kTurnBaseDegPerSec = 90.0;    // initial rate for precise small turns
static constexpr double kTurnMaxDegPerSec = 300.0;    // cap reached after holding the key
static constexpr double kTurnAccelDegPerSec2 = 360.0; // ramp-up acceleration (~0.6s to cap)

#define RENDER_X_RES 1024
#define RENDER_Y_RES 1024
#define HUD_PANEL_X_RES 384

// Default bottom-panel height (teletype event log). The actual reserved height is computed
// at runtime from the world's messageLog config (0 when the log is disabled); this value
// sizes the default window and matches the height of a full 4-line log.
#define HUD_PANEL_Y_RES 96
#define EVENT_LOG_LINE_HEIGHT 20
#define X_RES (RENDER_X_RES + HUD_PANEL_X_RES)
#define Y_RES (RENDER_Y_RES + HUD_PANEL_Y_RES)

#define PROJ_X_RES 1024
#define PROJ_Y_RES 1024

#define SCALE 500000
#define SPEED_FACTOR 2
#define RUNNING_SPEED_FACTOR 4

#define CAMERA_CEL_COL_POS 4
#define CAMERA_CEL_ROW_POS 4

#define TEST_SPRITE_TEXTURE_BASE 0x100
#define TEST_SPRITE_VIEW_COUNT 8



/* -------------------------------------------------------------------------- */

// Global Variables:
HINSTANCE g_hInstance;                // current instance
TCHAR g_szAppTitle[] = NURCADE_PLAYER_TITLE;
TCHAR g_szAppWinClass[] = "NURCADE";
HWND g_hWnd;


/* -------------------------------------------------------------------------- */

// Foward declarations of functions included in this code module:
static ATOM WRCstRegisterClass(HINSTANCE hInstance);
LRESULT CALLBACK  WndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK  About(HWND, UINT, WPARAM, LPARAM);

static void MovePlayer(double deltaSeconds);
static void Render3DEnvironment();
static bool LoadProjectIntoEngine(const std::string& projectPath);
static bool LoadProjectOrWorldIntoEngine(const std::string& path);
static bool LoadDefaultWorldIntoEngine();
static bool SwitchToActiveLayer(
	const SceneLoader::PlayerStart* targetPlayerStart,
	bool preservePlayerStats);
static bool OpenProjectFromMenu(HWND hWnd);
static void UpdateActors(double deltaSeconds);
static void UpdateLayerTransition(double deltaSeconds);
static void hideElevatorSelectionPanel() noexcept;
static void ToggleBackgroundMusic();
static void ToggleSoundEffects();
static void TogglePlayerImmortal();
static void GivePlayerAllKeys();
static void GivePlayerAllWeapons();
static void RefillPlayerAmmo();
static void RefillPlayerEnergy();
static void AdjustBackgroundMusicVolume(int deltaPercent);
static void ResetBackgroundMusicVolume();
static void SetProjectionWindowScale(double scale, bool fitToScreen);

static bool g_fullscreen = false;
static ULONGLONG g_fullscreenHelpUntil = 0;
static constexpr ULONGLONG kFullscreenHelpMs = 5000;
static constexpr UINT_PTR kCursorIdleTimer = 1;
static constexpr UINT kCursorIdleMs = 2500;
static std::optional<LPARAM> g_lastMousePosition;
static bool g_cursorHidden = false;
static WINDOWPLACEMENT g_windowedPlacement{ sizeof(WINDOWPLACEMENT) };
static LONG_PTR g_windowedStyle = 0;
static HMENU g_windowedMenu = nullptr;
static BOOL g_bActive = FALSE;   // Is application active?
static Cell g_current_cell_of_player = 0;

std::unique_ptr<WorldMap> theWorldMap;
std::unique_ptr<Player> g_player;

static std::optional<LandingIntro> g_landingIntro;
static InstrumentReadings g_instruments; // On board the ship or the train.
static Footsteps g_footsteps;
static std::string g_bundledFootstepDir;

std::unique_ptr<RaycastEngine> g_softwareRenderer;
OpenGLLighting g_sceneLighting{ 1.0, 100.0 };
static VirtualClock g_virtualClock;
SpriteCollection g_sceneSprites;
namespace {
	void announcePlayerDeath();
	void playWorldSoundEffect(const char* relativePath, int volumePercent = 100, std::stop_token stop = {});
}
PlayerLife g_playerLife{ .onDeath = announcePlayerDeath };
static ActorSounds g_actorSounds{ [](const std::string& file, int volumePercent, std::stop_token stop) {
	playWorldSoundEffect(file.c_str(), volumePercent, std::move(stop));
} };
static Combat g_combat{ g_playerLife, g_actorSounds };
static ActorScene currentActorScene();
bool g_resetSimulationClock = false;
bool g_playerMovingThisFrame = false;

Arsenal g_arsenal;
PlayerKit g_playerKit;
HudImages g_hudImages;



static void guideSays(const std::string& message);
static Guide g_guide{ guideSays };
static void companionSays(const std::string& message);
static Companion g_companion{ companionSays };

Mission g_mission;
GameCheckpoint g_autoCheckpoint;
PauseMenu g_pauseMenu; // The game waits while it is open.
std::optional<GameInfo> g_gameInfo; // Of a finished game.
TitleScreen g_title; // Takes the place of the game while it is open.
CampaignMap g_campaignMap; // So does the map, that comes before the title screen.
std::function<void()> g_afterCampaignMap;
const SavedGame* g_resuming = nullptr; // Set while LoadProjectIntoEngine brings a saved game back.
bool g_gameCompleted = false;
bool g_gameCompletedMessageShown = false;
bool g_purged = false; // The enemies of the last level are falling.
bool g_endingHeard = false; // What the mission plays at its goal has begun.
double g_missionElapsedSeconds = 0.0;
MissionSummary g_missionSummary;
CampaignProgress g_campaign; // From the previous worlds of the story.
bool g_briefingOpen = false; // The game waits for the player.
bool g_missionStatusOpen = false;
bool g_goalLocked = false; // The player has been told.

// A project load owns one parsed snapshot. Floor changes reuse its immutable
// definitions and images, while an explicit reload reads the files again.
struct ProjectAssets {
	nlohmann::json project;
	nlohmann::json externalWorld;
	std::map<std::tuple<std::string, int, int>, std::weak_ptr<Texture>> images;

	const nlohmann::json& world() const { return externalWorld.is_null() ? project : externalWorld; }

	std::shared_ptr<Texture> texture(const std::string& path, int width, int height) {
		auto& slot = images[{ path, width, height }];
		if (auto cached = slot.lock()) return cached;
		auto loaded = loadTextureFromFile(path, width, height);
		slot = loaded;
		return loaded;
	}
};
ProjectAssets g_projectAssets;
std::string g_currentProjectPath;
std::string g_currentWorldPath;
std::string g_currentWorldDir;
std::string g_currentProjectDir;
std::string g_activeLayerId;
Lifts g_lifts;
// The floor buttons as last drawn, for the mouse.
LiftButtons g_liftButtons;
std::vector<std::string> g_developerLayerMenuIds;
HMENU g_developerLayerMenu = nullptr;
BackgroundMusicPlayer g_backgroundMusicPlayer;
TextToSpeechPlayer g_textToSpeechPlayer;
std::string g_backgroundMusicPath;
bool g_backgroundMusicLoop = true;
bool g_backgroundMusicCurrentLoop = true;
bool g_backgroundMusicEnabled = true;
bool g_backgroundMusicWarningShown = false;
int g_backgroundMusicVolumePercent = 80;
int g_backgroundMusicInitialVolumePercent = 80;
bool g_soundEffectWarningShown = false;
bool g_textToSpeechWarningShown = false;
bool g_soundEffectsEnabled = true;
bool g_eventSpeechEnabled = false;
bool g_guideSpeechEnabled = true;
bool g_developerMode = false;
double g_projectionWindowScale = 1.0;
bool g_projectionWindowFitToScreen = false;
SavePoints g_savePoints;
bool g_savePointEnterWasPressed = false;
bool g_savePointEscapeWasPressed = false;
// Set when Esc closes an overlay; the rest of that press is ignored until Esc is released.
bool g_escapeConsumedByOverlay = false;
ULONGLONG g_lastDoorEffectTimeMs = 0;
int g_lastDoorEffectRow = -1;
int g_lastDoorEffectColumn = -1;

// Teletype event log shown in the bottom panel: a short rolling history of gameplay
// events (pickups, keys, health, ammo, ...). Newest messages appear at the bottom.
EventLog g_eventLog;
bool g_silenceReported = false;

// Per-frame performance stats (exponentially smoothed), shown as an on-screen
// FPS / phase breakdown in the HUD. Written each frame by the main loop and
// Render3DEnvironment, read by drawRuntimeHud. Toggle with F6.
struct FrameStats {
	double fps = 0.0;
	double frameMs = 0.0;    // full loop iteration (incl. message pump)
	double updateMs = 0.0;   // MovePlayer + UpdateActors
	double renderMs = 0.0;   // RaycastEngine::renderToFrameBuffer
	double presentMs = 0.0;  // presentFrameBuffer (GDI upscale blit)
	double hudMs = 0.0;      // drawRuntimeHud (this overlay; one frame behind)
};

FrameStats g_frameStats;
bool g_showPerfHud = false;

// Hardware-accelerated presenter (Direct2D). When ready, it replaces the
// DirectDraw + GDI StretchDIBits present path; otherwise the legacy path is
// used for both the regular window and the borderless fullscreen window.
D2dPresenter g_presenter;
PlayerCapture g_capture;
std::unique_ptr<OpenGLRenderer> g_openGLRenderer;

inline void emaUpdate(double& accumulator, double sample) noexcept {
	constexpr double alpha = 0.1; // smoothing factor
	accumulator = accumulator <= 0.0
		? sample
		: accumulator + alpha * (sample - accumulator);
}

namespace {
	std::string formatDouble(double value, int decimals);

	int clampInt(int value, int minValue, int maxValue) noexcept
	{
		return (std::min)(maxValue, (std::max)(minValue, value));
	}

	// In the language of the player.
	int showMessage(HWND window, const std::string& text, const std::string& title, UINT type)
	{
		return MessageBoxW(window, wideText(translated(text)).c_str(), wideText(translated(title)).c_str(), type);
	}

	enum class SpeechSource { Event, Guide, Captive, Test };
	void pushEventMessage(const std::string& text, SpeechSource source = SpeechSource::Event)
	{
		if (text.empty()) {
			return;
		}

		const auto speaker = source == SpeechSource::Guide ? "Guide: "
			: source == SpeechSource::Captive ? g_mission.plan().captiveName + ": " : std::string();
		addEvent(g_eventLog, speaker + text, GetTickCount64());

		if (source == SpeechSource::Test || (speaker.empty() ? g_eventSpeechEnabled : g_guideSpeechEnabled)) {
			std::string error;
			if (!g_textToSpeechPlayer.speak(text, source == SpeechSource::Captive ? g_mission.plan().captiveVoice : Voice::Guide, &error)
				&& !g_textToSpeechWarningShown) {
				showMessage(
					g_hWnd,
					("Could not read event message with text-to-speech:\n" + error).c_str(),
					g_szAppTitle,
					MB_OK | MB_ICONWARNING);
				g_textToSpeechWarningShown = true;
			}
		}
	}

	struct GdiObjectDeleter {
		void operator()(HGDIOBJ object) const noexcept
		{
			if (object) {
				DeleteObject(object);
			}
		}
	};

	struct DcDeleter {
		void operator()(HDC hdc) const noexcept
		{
			if (hdc) {
				DeleteDC(hdc);
			}
		}
	};

	using BitmapHandle =
		std::unique_ptr<std::remove_pointer<HBITMAP>::type, GdiObjectDeleter>;
	using BrushHandle =
		std::unique_ptr<std::remove_pointer<HBRUSH>::type, GdiObjectDeleter>;
	using PenHandle =
		std::unique_ptr<std::remove_pointer<HPEN>::type, GdiObjectDeleter>;
	using MemoryDcHandle =
		std::unique_ptr<std::remove_pointer<HDC>::type, DcDeleter>;

	class SelectObjectScope {
	public:
		SelectObjectScope(HDC hdc, HGDIOBJ object) noexcept
			: m_hdc(hdc)
			, m_previous(object != nullptr ? SelectObject(hdc, object) : nullptr)
		{}

		~SelectObjectScope()
		{
			if (m_hdc && m_previous) {
				SelectObject(m_hdc, m_previous);
			}
		}

	private:
		HDC m_hdc = nullptr;
		HGDIOBJ m_previous = nullptr;
	};

	std::string trimQuotesAndWhitespace(std::string text)
	{
		while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '"')) {
			text.erase(text.begin());
		}

		while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '"')) {
			text.pop_back();
		}

		return text;
	}

	bool endsWithIgnoreCase(const std::string& value, const std::string& suffix)
	{
		if (value.size() < suffix.size()) {
			return false;
		}

		return std::equal(suffix.rbegin(), suffix.rend(), value.rbegin(),
			[](char lhs, char rhs) {
				return std::tolower(static_cast<unsigned char>(lhs))
					== std::tolower(static_cast<unsigned char>(rhs));
			});
	}

	bool looksLikeWorldJson(const std::string& path)
	{
		if (endsWithIgnoreCase(path, ".world.json")) {
			return true;
		}

		std::ifstream input(path);
		if (!input.is_open()) {
			return false;
		}

		std::string text;
		text.resize(4096);
		input.read(&text[0], static_cast<std::streamsize>(text.size()));
		text.resize(static_cast<size_t>(input.gcount()));

		return text.find("\"format\"") != std::string::npos
			&& text.find("\"nurcade.world\"") != std::string::npos;
	}

	std::vector<std::string> splitCommandLine(LPSTR lpCmdLine)
	{
		std::vector<std::string> args;
		if (!lpCmdLine) {
			return args;
		}

		const std::string text(lpCmdLine);
		std::string current;
		bool inQuotes = false;
		for (char ch : text) {
			if (ch == '"') {
				inQuotes = !inQuotes;
				continue;
			}

			if (!inQuotes && (ch == ' ' || ch == '\t')) {
				if (!current.empty()) {
					args.push_back(current);
					current.clear();
				}
				continue;
			}

			current.push_back(ch);
		}

		if (!current.empty()) {
			args.push_back(current);
		}

		return args;
	}

	enum class RendererBackend { Software, OpenGL };

	std::optional<RendererBackend> g_requestedRenderer;
	int g_worldFormatVersion = 2;

	RendererBackend activeRendererBackend() noexcept
	{
		return g_openGLRenderer ? RendererBackend::OpenGL : RendererBackend::Software;
	}

	// High draws the scene at display resolution with antialiasing. Fast caps it at 1080 lines.
	enum class SceneQuality { High, Fast };
	SceneQuality g_sceneQuality = SceneQuality::High;

	std::unique_ptr<LoadingScreen> g_loadingScreen;

	// The icons of the window are too small for a whole screen.
	std::shared_ptr<Texture> loadingLogo()
	{
		const auto resource = FindResource(nullptr, MAKEINTRESOURCE(IDR_LOADING_LOGO), RT_RCDATA);
		const auto data = resource ? LoadResource(nullptr, resource) : nullptr;
		return data ? loadTextureFromMemory(LockResource(data), SizeofResource(nullptr, resource)) : nullptr;
	}

	void showLoadingScreen(HWND window)
	{
		static const auto logo = loadingLogo();
		g_loadingScreen = std::make_unique<LoadingScreen>(window, logo, g_gameInfo ? g_gameInfo->title : "nuRCADE");
	}

	// Does nothing when a level changes during the game.
	void reportLoading(double fraction, const char* stage)
	{
		if (g_loadingScreen) {
			g_loadingScreen->report(fraction, stage);
		}
	}

	std::unique_ptr<OpenGLRenderer> makeOpenGLRenderer()
	{
		auto renderer = std::make_unique<OpenGLRenderer>(SCALE);
		renderer->setAntialiasing(g_sceneQuality == SceneQuality::High ? 4 : 1);
		renderer->setAmbientOcclusion(g_sceneQuality == SceneQuality::High);
		const auto driver = "nuRCADE OpenGL " + renderer->driverDescription() + "\n";
		OutputDebugStringA(driver.c_str());
		return renderer;
	}

	void updateRendererMenuAndTitle() noexcept
	{
		const bool openGL = activeRendererBackend() == RendererBackend::OpenGL;
		SetWindowTextA(g_hWnd, g_gameInfo ? g_gameInfo->title.c_str() : openGL ? "nuRCADE Player [OpenGL]" : g_szAppTitle);
		g_presenter.init(g_hWnd, openGL);
		if (const auto menu = g_fullscreen ? g_windowedMenu : GetMenu(g_hWnd)) {
			CheckMenuItem(menu, ID_VIEW_RENDERER_SOFTWARE, MF_BYCOMMAND | (openGL ? MF_UNCHECKED : MF_CHECKED));
			CheckMenuItem(menu, ID_VIEW_RENDERER_OPENGL, MF_BYCOMMAND | (openGL ? MF_CHECKED : MF_UNCHECKED));
			CheckMenuRadioItem(menu, ID_VIEW_QUALITY_HIGH, ID_VIEW_QUALITY_FAST,
				g_sceneQuality == SceneQuality::High ? ID_VIEW_QUALITY_HIGH : ID_VIEW_QUALITY_FAST, MF_BYCOMMAND);
			for (const UINT item : { ID_VIEW_QUALITY_HIGH, ID_VIEW_QUALITY_FAST }) {
				EnableMenuItem(menu, item, MF_BYCOMMAND | (openGL ? MF_ENABLED : MF_GRAYED));
			}
			DrawMenuBar(g_hWnd);
		}
	}

	void configureDeveloperMenus();
	void translateMenu(HMENU menu);
	void updateBackgroundMusicMenu();

	// Starts again from the English menus of the program.
	void removeLanguageMenu(HMENU menu)
	{
		for (int item = GetMenuItemCount(menu) - 1; item >= 0; --item) {
			if (const auto popup = GetSubMenu(menu, item)) {
				if (GetMenuItemID(popup, 0) == ID_VIEW_LANGUAGE_ENGLISH) {
					DeleteMenu(menu, item, MF_BYPOSITION);
				}
				else {
					removeLanguageMenu(popup);
				}
			}
		}
	}

	void rebuildMenus()
	{
		if (g_gameInfo) {
			// A finished game shows no menus. Its options are on the title screen.
			DestroyMenu(g_fullscreen ? std::exchange(g_windowedMenu, nullptr) : GetMenu(g_hWnd));
			SetMenu(g_hWnd, nullptr);
			updateRendererMenuAndTitle();
			return;
		}
		const auto menu = LoadMenu(GetModuleHandle(nullptr), MAKEINTRESOURCE(IDC_NURCADE));
		if (!menu) {
			return;
		}
		translateMenu(menu);
		if (!hasTranslation()) {
			removeLanguageMenu(menu);
		}
		CheckMenuRadioItem(menu, ID_VIEW_LANGUAGE_ENGLISH, ID_VIEW_LANGUAGE_ITALIAN,
			language() == Language::Italian ? ID_VIEW_LANGUAGE_ITALIAN : ID_VIEW_LANGUAGE_ENGLISH, MF_BYCOMMAND);
		const auto previous = g_fullscreen ? g_windowedMenu : GetMenu(g_hWnd);
		if (g_fullscreen) {
			g_windowedMenu = menu;
		}
		else {
			SetMenu(g_hWnd, menu);
		}
		// The list of levels belongs to the old menu.
		g_developerLayerMenu = nullptr;
		g_developerLayerMenuIds.clear();
		DestroyMenu(previous);
		configureDeveloperMenus();
		updateBackgroundMusicMenu();
		updateRendererMenuAndTitle();
	}

	struct CommandLineOptions {
		std::string projectPath;
		RendererBackend renderer = RendererBackend::OpenGL;
		std::string rendererError;
		bool backgroundMusicEnabled = true;
		bool soundEffectsEnabled = true;
		bool playerImmortal = false;
		bool testTextToSpeech = false;
		bool developerMode = false;
		bool startWindowed = false;
		bool resume = false; // The saved game.
		std::optional<Difficulty> difficulty; // A finished game starts at once with it.
		std::optional<Language> language; // Otherwise the one chosen before, or the one of Windows.
	};

	CommandLineOptions parseCommandLineOptions(LPSTR lpCmdLine)
	{
		CommandLineOptions options;
		for (const auto& arg : splitCommandLine(lpCmdLine)) {
			const auto trimmed = trimQuotesAndWhitespace(arg);
			if (trimmed.empty()) {
				continue;
			}

			if (trimmed == "--renderer=opengl") {
				options.renderer = RendererBackend::OpenGL;
				continue;
			}
			if (trimmed == "--renderer=software") {
				options.renderer = RendererBackend::Software;
				continue;
			}
			if (trimmed == "--renderer" || trimmed.starts_with("--renderer=")) {
				options.rendererError = "Use --renderer=software or --renderer=opengl.";
				continue;
			}

			if (trimmed == "--quality=high" || trimmed == "--quality=fast") {
				g_sceneQuality = trimmed == "--quality=high" ? SceneQuality::High : SceneQuality::Fast;
				continue;
			}

			if (trimmed == "--windowed") {
				options.startWindowed = true;
				continue;
			}

			if (trimmed.starts_with("--language=")) {
				options.language = languageFromCode(trimmed.substr(11));
				continue;
			}

			if (trimmed.starts_with("--difficulty=")) {
				options.difficulty = difficultyFromCode(trimmed.substr(13));
				continue;
			}

			if (trimmed == "--continue") {
				options.resume = true;
				continue;
			}

			if (trimmed == "--no-music" || trimmed == "/nomusic") {
				options.backgroundMusicEnabled = false;
				continue;
			}

			if (trimmed == "--no-effects" || trimmed == "/noeffects") {
				options.soundEffectsEnabled = false;
				continue;
			}

			if (trimmed == "--immortal" || trimmed == "/immortal"
				|| trimmed == "--god" || trimmed == "/god") {
				options.playerImmortal = true;
				continue;
			}

			if (trimmed == "--tts-test") {
				options.testTextToSpeech = true;
				continue;
			}

			if (trimmed == "--dev") {
				options.developerMode = true;
				continue;
			}

			if (endsWithIgnoreCase(trimmed, ".json")) {
				options.projectPath = trimmed;
			}
		}

		return options;
	}

	// Next to the program.
	std::filesystem::path bundledGameFile()
	{
		std::array<wchar_t, 32768> program{};
		const auto length = GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size()));
		const auto file = std::filesystem::path(std::wstring(program.data(), length)).parent_path() / "game.json";
		std::error_code error;
		return length > 0 && std::filesystem::is_regular_file(file, error) ? file : std::filesystem::path();
	}

	std::string findBundledDemoFile(const std::string& name)
	{
		std::array<char, MAX_PATH> executablePath{};
		const auto length = GetModuleFileNameA(nullptr, executablePath.data(), static_cast<DWORD>(executablePath.size()));
		const auto executableDirectory = length > 0 && length < executablePath.size()
			? directoryOf(executablePath.data()) : std::string{};
		const auto buildDirectory = executableDirectory.empty() ? std::string{} : executableDirectory + "../";
		for (const auto& directory : { executableDirectory, buildDirectory, std::string{} }) {
			auto path = joinPath(directory, "res/worlds/demo_embedded/" + name);
			const auto attributes = GetFileAttributesA(path.c_str());
			if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
				return path;
			}
		}
		return {};
	}

	std::string currentWorldAssetBaseDir()
	{
		return g_currentWorldDir.empty()
			? g_currentProjectDir
			: g_currentWorldDir;
	}

	bool fileExists(const std::string& path) noexcept
	{
		return !path.empty()
			&& GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	std::string firstExistingPath(
		const std::string& baseDir,
		const std::vector<std::string>& relativePaths)
	{
		for (const auto& relativePath : relativePaths) {
			auto path = joinPath(baseDir, relativePath);
			if (fileExists(path)) {
				return path;
			}
		}

		return {};
	}

	int clampPercent(int value) noexcept
	{
		if (value < 0) {
			return 0;
		}

		if (value > 100) {
			return 100;
		}

		return value;
	}

	double clampProjectionWindowScale(double scale) noexcept
	{
		if (scale < 0.5) {
			return 0.5;
		}

		if (scale > 3.0) {
			return 3.0;
		}

		return scale;
	}

	int projectionWindowScaleMenuId(double scale) noexcept
	{
		struct ScaleMenuItem {
			double scale = 1.0;
			int id = 0;
		};

		static const ScaleMenuItem items[] = {
			{ 0.75, ID_VIEW_PROJECTION_75 },
			{ 0.90, ID_VIEW_PROJECTION_90 },
			{ 1.00, ID_VIEW_PROJECTION_100 },
			{ 1.25, ID_VIEW_PROJECTION_125 },
			{ 1.50, ID_VIEW_PROJECTION_150 },
			{ 2.00, ID_VIEW_PROJECTION_200 },
		};

		for (const auto& item : items) {
			if (std::abs(scale - item.scale) < 0.005) {
				return item.id;
			}
		}

		return 0;
	}

	RECT adjustedWindowRectForClientSize(int clientWidth, int clientHeight)
	{
		RECT windowRect{ 0, 0, clientWidth, clientHeight };
		const auto style = g_hWnd
			? static_cast<DWORD>(GetWindowLongPtr(g_hWnd, GWL_STYLE))
			: static_cast<DWORD>(WS_POPUPWINDOW | WS_CAPTION | WS_BORDER);
		const auto exStyle = g_hWnd
			? static_cast<DWORD>(GetWindowLongPtr(g_hWnd, GWL_EXSTYLE))
			: static_cast<DWORD>(WS_EX_TOPMOST);
		const auto hasMenu = g_hWnd && GetMenu(g_hWnd) != nullptr;
		AdjustWindowRectEx(&windowRect, style, hasMenu, exStyle);
		return windowRect;
	}

	bool monitorWorkAreaForWindow(RECT& workArea) noexcept
	{
		if (!g_hWnd) {
			return false;
		}

		MONITORINFO monitorInfo{};
		monitorInfo.cbSize = sizeof(monitorInfo);
		const auto monitor = MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST);
		if (!monitor || !GetMonitorInfo(monitor, &monitorInfo)) {
			return false;
		}

		workArea = monitorInfo.rcWork;
		return true;
	}

	bool outerWindowFitsWorkArea(double scale, const RECT& workArea)
	{
		const auto clientWidth =
			static_cast<int>(std::round(RENDER_X_RES * scale)) + HUD_PANEL_X_RES;
		const auto clientHeight =
			static_cast<int>(std::round(RENDER_Y_RES * scale)) + HUD_PANEL_Y_RES;
		auto windowRect = adjustedWindowRectForClientSize(clientWidth, clientHeight);
		const auto windowWidth = static_cast<int>(windowRect.right - windowRect.left);
		const auto windowHeight = static_cast<int>(windowRect.bottom - windowRect.top);
		return windowWidth <= workArea.right - workArea.left
			&& windowHeight <= workArea.bottom - workArea.top;
	}

	double projectionWindowFitScaleToScreen()
	{
		RECT workArea{};
		if (!monitorWorkAreaForWindow(workArea)) {
			return 1.0;
		}

		double low = 0.5;
		double high = 3.0;
		for (int iteration = 0; iteration < 32; ++iteration) {
			const auto mid = (low + high) * 0.5;
			if (outerWindowFitsWorkArea(mid, workArea)) {
				low = mid;
			}
			else {
				high = mid;
			}
		}

		return clampProjectionWindowScale(low);
	}

	void resizeWindowForProjectionScale(double scale)
	{
		if (!g_hWnd || g_fullscreen) {
			return;
		}

		RECT workArea{};
		monitorWorkAreaForWindow(workArea);

		const auto clientWidth =
			static_cast<int>(std::round(RENDER_X_RES * scale)) + HUD_PANEL_X_RES;
		const auto clientHeight =
			static_cast<int>(std::round(RENDER_Y_RES * scale)) + HUD_PANEL_Y_RES;
		auto windowRect = adjustedWindowRectForClientSize(clientWidth, clientHeight);
		const auto windowWidth = static_cast<int>(windowRect.right - windowRect.left);
		const auto windowHeight = static_cast<int>(windowRect.bottom - windowRect.top);

		auto windowX = 0;
		auto windowY = 0;
		if (workArea.right > workArea.left && workArea.bottom > workArea.top) {
			const auto workWidth = static_cast<int>(workArea.right - workArea.left);
			const auto workHeight = static_cast<int>(workArea.bottom - workArea.top);
			windowX = static_cast<int>(workArea.left)
				+ (std::max)(0, (workWidth - windowWidth) / 2);
			windowY = static_cast<int>(workArea.top)
				+ (std::max)(0, (workHeight - windowHeight) / 2);
		}

		SetWindowPos(
			g_hWnd,
			nullptr,
			windowX,
			windowY,
			windowWidth,
			windowHeight,
			SWP_NOZORDER | SWP_NOACTIVATE);
		InvalidateRect(g_hWnd, nullptr, FALSE);
	}

	void updateProjectionWindowMenu(HMENU menu)
	{
		static const int scaleIds[] = {
			ID_VIEW_PROJECTION_75,
			ID_VIEW_PROJECTION_90,
			ID_VIEW_PROJECTION_100,
			ID_VIEW_PROJECTION_125,
			ID_VIEW_PROJECTION_150,
			ID_VIEW_PROJECTION_200,
			ID_VIEW_PROJECTION_FIT_SCREEN,
		};

		for (const auto id : scaleIds) {
			CheckMenuItem(menu, id, MF_BYCOMMAND | MF_UNCHECKED);
		}

		if (g_projectionWindowFitToScreen) {
			CheckMenuItem(
				menu,
				ID_VIEW_PROJECTION_FIT_SCREEN,
				MF_BYCOMMAND | MF_CHECKED);
			return;
		}

		const auto presetId = projectionWindowScaleMenuId(g_projectionWindowScale);
		if (presetId != 0) {
			CheckMenuItem(menu, presetId, MF_BYCOMMAND | MF_CHECKED);
		}
	}

	// A translation has no mnemonic of its own, so Windows uses the first letter. The shortcut after the tab stays.
	std::string menuText(const std::string& english)
	{
		const auto tab = (std::min)(english.find('\t'), english.size());
		auto name = english.substr(0, tab);
		replaceAllInPlace(name, "&", "");
		const auto shown = translated(name);
		return shown == name ? english : shown + english.substr(tab);
	}

	void translateMenu(HMENU menu)
	{
		const auto count = GetMenuItemCount(menu);
		for (int index = 0; index < count; ++index) {
			char text[128]{};
			MENUITEMINFOA item{ .cbSize = sizeof(MENUITEMINFOA), .fMask = MIIM_STRING | MIIM_FTYPE,
				.dwTypeData = text, .cch = sizeof(text) };
			if (GetMenuItemInfoA(menu, index, TRUE, &item) && !(item.fType & MFT_SEPARATOR)) {
				auto shown = wideText(menuText(text));
				MENUITEMINFOW translation{ .cbSize = sizeof(MENUITEMINFOW), .fMask = MIIM_STRING, .dwTypeData = shown.data() };
				SetMenuItemInfoW(menu, index, TRUE, &translation);
			}
			if (const auto submenu = GetSubMenu(menu, index)) {
				translateMenu(submenu);
			}
		}
	}

	void updateBackgroundMusicMenu()
	{
		if (!g_hWnd) {
			return;
		}

		const auto menu = g_fullscreen ? g_windowedMenu : GetMenu(g_hWnd);
		if (!menu) {
			return;
		}

		CheckMenuItem(
			menu,
			ID_AUDIO_BACKGROUND_MUSIC,
			MF_BYCOMMAND | (g_backgroundMusicEnabled ? MF_CHECKED : MF_UNCHECKED));

		CheckMenuItem(
			menu,
			ID_AUDIO_SOUND_EFFECTS,
			MF_BYCOMMAND | (g_soundEffectsEnabled ? MF_CHECKED : MF_UNCHECKED));

		CheckMenuItem(menu, ID_AUDIO_GUIDE_SPEECH,
			MF_BYCOMMAND | (g_guideSpeechEnabled ? MF_CHECKED : MF_UNCHECKED));
		CheckMenuItem(
			menu,
			ID_AUDIO_EVENT_SPEECH,
			MF_BYCOMMAND | (g_eventSpeechEnabled ? MF_CHECKED : MF_UNCHECKED));

		CheckMenuItem(
			menu,
			ID_GAME_IMMORTAL,
			MF_BYCOMMAND | (g_playerLife.immortal ? MF_CHECKED : MF_UNCHECKED));

		const auto volumeText = wideText(menuText("Volume &up\tF11")
			+ " (" + std::to_string(g_backgroundMusicVolumePercent) + "%)");
		ModifyMenuW(
			menu,
			ID_AUDIO_VOLUME_UP,
			MF_BYCOMMAND | MF_STRING,
			ID_AUDIO_VOLUME_UP,
			volumeText.c_str());

		const auto volumeMenuState = g_backgroundMusicPath.empty()
			? MF_GRAYED
			: MF_ENABLED;
		EnableMenuItem(menu, ID_AUDIO_VOLUME_DOWN, MF_BYCOMMAND | volumeMenuState);
		EnableMenuItem(menu, ID_AUDIO_VOLUME_UP, MF_BYCOMMAND | volumeMenuState);
		EnableMenuItem(menu, ID_AUDIO_VOLUME_RESET, MF_BYCOMMAND | volumeMenuState);
		updateProjectionWindowMenu(menu);
	}

	int topLevelMenuIndexContainingCommand(HMENU menu, UINT commandId) noexcept
	{
		if (!menu) {
			return -1;
		}

		const auto count = GetMenuItemCount(menu);
		for (int index = 0; index < count; ++index) {
			const auto submenu = GetSubMenu(menu, index);
			if (submenu != nullptr
				&& GetMenuState(submenu, commandId, MF_BYCOMMAND) != UINT(-1)) {
				return index;
			}
		}

		return -1;
	}

	void removeDeveloperLayerMenu(HMENU menu) noexcept
	{
		if (!menu || !g_developerLayerMenu) {
			return;
		}

		const auto count = GetMenuItemCount(menu);
		for (int index = 0; index < count; ++index) {
			if (GetSubMenu(menu, index) == g_developerLayerMenu) {
				RemoveMenu(menu, index, MF_BYPOSITION);
				break;
			}
		}

		DestroyMenu(g_developerLayerMenu);
		g_developerLayerMenu = nullptr;
		g_developerLayerMenuIds.clear();
	}

	void configureDeveloperMenus()
	{
		if (!g_hWnd) {
			return;
		}

		const auto menu = g_fullscreen ? g_windowedMenu : GetMenu(g_hWnd);
		if (!menu) {
			return;
		}

		removeDeveloperLayerMenu(menu);
		const auto gameMenuIndex =
			topLevelMenuIndexContainingCommand(menu, ID_GAME_IMMORTAL);
		if (!g_developerMode) {
			if (gameMenuIndex >= 0) {
				RemoveMenu(menu, gameMenuIndex, MF_BYPOSITION);
			}
			DrawMenuBar(g_hWnd);
			return;
		}

		if (!g_lifts.layerNames().empty()) {
			g_developerLayerMenu = CreatePopupMenu();
			if (g_developerLayerMenu != nullptr) {
				for (const auto& [layerId, displayName] : g_lifts.layerNames()) {
					if (g_developerLayerMenuIds.size()
						>= ID_DEV_LEVEL_LAST - ID_DEV_LEVEL_FIRST + 1) {
						break;
					}

					auto label = translated(displayName.empty()
						? std::string("Uncharted destination")
						: displayName);
					replaceAllInPlace(label, "&", "&&");
					const auto commandId = ID_DEV_LEVEL_FIRST
						+ static_cast<UINT>(g_developerLayerMenuIds.size());
					AppendMenuW(
						g_developerLayerMenu,
						MF_STRING,
						commandId,
						wideText(label).c_str());
					g_developerLayerMenuIds.push_back(layerId);
				}

				AppendMenuW(
					menu,
					MF_POPUP,
					reinterpret_cast<UINT_PTR>(g_developerLayerMenu),
					wideText(menuText("&Level")).c_str());
				for (size_t index = 0; index < g_developerLayerMenuIds.size(); ++index) {
					if (g_developerLayerMenuIds[index] == g_activeLayerId) {
						CheckMenuRadioItem(
							g_developerLayerMenu,
							ID_DEV_LEVEL_FIRST,
							ID_DEV_LEVEL_LAST,
							ID_DEV_LEVEL_FIRST + static_cast<UINT>(index),
							MF_BYCOMMAND);
						break;
					}
				}
			}
		}

		DrawMenuBar(g_hWnd);
	}

	void applyBackgroundMusicState()
	{
		updateBackgroundMusicMenu();

		if (!g_backgroundMusicEnabled || g_backgroundMusicPath.empty()) {
			g_backgroundMusicPlayer.stop();
			return;
		}

		if (g_backgroundMusicPlayer.isOpen()
			&& g_backgroundMusicPlayer.currentPath() == g_backgroundMusicPath
			&& g_backgroundMusicCurrentLoop == g_backgroundMusicLoop) {
			std::string error;
			if (!g_backgroundMusicPlayer.setVolumePercent(
				g_backgroundMusicVolumePercent,
				&error)
				&& !g_backgroundMusicWarningShown) {
				showMessage(
					g_hWnd,
					("Could not set background music volume:\n" + error).c_str(),
					g_szAppTitle,
					MB_OK | MB_ICONWARNING);
				g_backgroundMusicWarningShown = true;
			}
			return;
		}

		std::string error;
		if (!g_backgroundMusicPlayer.play(
			g_backgroundMusicPath,
			g_backgroundMusicLoop,
			g_backgroundMusicVolumePercent,
			&error)) {
			g_backgroundMusicPlayer.stop();
			if (!g_backgroundMusicWarningShown) {
				showMessage(
					g_hWnd,
					("Could not play background music:\n" + error).c_str(),
					g_szAppTitle,
					MB_OK | MB_ICONWARNING);
				g_backgroundMusicWarningShown = true;
			}
			return;
		}

		g_backgroundMusicCurrentLoop = g_backgroundMusicLoop;
	}

	void setBackgroundMusicFromScene(
		const SceneLoader::Scene* scene,
		const std::string& projectDir)
	{
		g_backgroundMusicPath.clear();
		g_backgroundMusicLoop = true;
		g_backgroundMusicVolumePercent = g_backgroundMusicInitialVolumePercent;
		g_backgroundMusicWarningShown = false;

		if (scene != nullptr
			&& scene->backgroundMusic.enabled
			&& !scene->backgroundMusic.file.empty()) {
			g_backgroundMusicPath = joinPath(projectDir, scene->backgroundMusic.file);
			g_backgroundMusicLoop = scene->backgroundMusic.loop;
			g_backgroundMusicVolumePercent =
				clampPercent(scene->backgroundMusic.volumePercent);
			g_backgroundMusicInitialVolumePercent = g_backgroundMusicVolumePercent;
		}

		applyBackgroundMusicState(); // The same music goes on from one level to the next.
	}

	void playDoorOpeningEffectAt(int row, int column)
	{
		if (!g_soundEffectsEnabled) {
			return;
		}

		if (!theWorldMap || row < 0 || column < 0) {
			return;
		}

		const auto* block = theWorldMap->blockAtCell(row, column);
		if (block == nullptr || block->door.openSound.empty()) {
			return;
		}

		const auto now = GetTickCount64();
		if (g_lastDoorEffectRow == row
			&& g_lastDoorEffectColumn == column
			&& now - g_lastDoorEffectTimeMs < 750) {
			return;
		}

		g_lastDoorEffectRow = row;
		g_lastDoorEffectColumn = column;
		g_lastDoorEffectTimeMs = now;

		const auto baseDir = currentWorldAssetBaseDir();
		std::string error;
		const auto soundPath = joinPath(baseDir, block->door.openSound);
		if (!SoundEffectPlayer::playOnce(
			soundPath,
			block->door.openSoundVolumePercent,
			&error)
			&& !g_soundEffectWarningShown) {
			showMessage(
				g_hWnd,
				("Could not play sound effect:\n" + error).c_str(),
				g_szAppTitle,
				MB_OK | MB_ICONWARNING);
			g_soundEffectWarningShown = true;
		}
	}

	bool playSoundEffectFile(const std::string& path, int volumePercent, std::stop_token stop = {})
	{
		const auto attributes = GetFileAttributesA(path.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
			return false;
		}

		std::string error;
		if (!SoundEffectPlayer::playOnce(path, volumePercent, &error, stop)
			&& !g_soundEffectWarningShown) {
			showMessage(
				g_hWnd,
				("Could not play sound effect:\n" + error).c_str(),
				g_szAppTitle,
				MB_OK | MB_ICONWARNING);
			g_soundEffectWarningShown = true;
		}
		return true;
	}

	void playWorldSoundEffect(const char* relativePath, int volumePercent, std::stop_token stop)
	{
		if (!g_soundEffectsEnabled || relativePath == nullptr || relativePath[0] == '\0') {
			return;
		}
		const auto baseDir = currentWorldAssetBaseDir();
		if (!baseDir.empty()) {
			const auto path = joinPath(baseDir, translatedSound(relativePath));
			if (!playSoundEffectFile(path, volumePercent, stop) && path.ends_with(".ogg")) {
				// Worlds exported before the demo sounds became Ogg Vorbis carry them as MP3.
				playSoundEffectFile(path.substr(0, path.size() - 4) + ".mp3", volumePercent, stop);
			}
		}
	}

	void updateFootsteps(Player::Point2d previousPosition, bool running)
	{
		if (!g_soundEffectsEnabled) {
			return;
		}
		const auto step = g_footsteps.advance(*theWorldMap, previousPosition, g_player->getPosition(), running);
		if (step && !playSoundEffectFile(
				joinPath(currentWorldAssetBaseDir(), "effects/footsteps/" + step->file), step->volumePercent)
			&& !g_bundledFootstepDir.empty()) {
			playSoundEffectFile(joinPath(g_bundledFootstepDir, step->file), step->volumePercent);
		}
	}

	void playDoorOpeningEffects(const std::vector<WorldMap::DoorEvent>& events)
	{
		for (const auto& event : events) {
			if (event.type != WorldMap::DoorEvent::Type::OpeningStarted) {
				continue;
			}

			playDoorOpeningEffectAt(event.row, event.column);
		}
	}

	void playWeaponSound(const std::string& file)
	{
		if (!g_soundEffectsEnabled || file.empty()) {
			return;
		}

		std::string error;
		if (!SoundEffectPlayer::playOnce(file, 100, &error)
			&& !g_soundEffectWarningShown) {
			showMessage(
				g_hWnd,
				("Could not play weapon sound effect:\n" + error).c_str(),
				g_szAppTitle,
				MB_OK | MB_ICONWARNING);
			g_soundEffectWarningShown = true;
		}
	}

	void announceWeaponReload()
	{
		const auto* weapon = g_arsenal.active();
		if (weapon != nullptr && theWorldMap != nullptr) {
			pushEventMessage(formatEventMessage(
				theWorldMap->messageLog().weaponReload,
				prettifyEventName(weapon->name().empty() ? "weapon" : weapon->name())));
		}
	}

	// Windows also reports the keys that the user types in other programs.
	bool pollKey(int virtualKey) noexcept
	{
		return GetFocus() == g_hWnd && (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
	}

	double maxDouble(double lhs, double rhs) noexcept
	{
		return lhs > rhs ? lhs : rhs;
	}

	double clampDouble(double value, double minValue, double maxValue) noexcept
	{
		if (value < minValue) {
			return minValue;
		}

		if (value > maxValue) {
			return maxValue;
		}

		return value;
	}

	void drawTint(
		HDC targetDc,
		int videoPosX,
		int videoPosY,
		int renderWidth,
		int renderHeight,
		COLORREF color,
		double opacity) noexcept
	{
		if (!targetDc || opacity <= 0.0
			|| renderWidth <= 0 || renderHeight <= 0) {
			return;
		}

		MemoryDcHandle overlayDc(CreateCompatibleDC(targetDc));
		if (!overlayDc) {
			return;
		}

		BitmapHandle overlayBitmap(CreateCompatibleBitmap(targetDc, 1, 1));
		if (!overlayBitmap) {
			return;
		}

		SelectObjectScope selectBitmap(overlayDc.get(), overlayBitmap.get());
		RECT overlayRect{ 0, 0, 1, 1 };
		BrushHandle brush(CreateSolidBrush(color));
		if (!brush) {
			return;
		}

		FillRect(overlayDc.get(), &overlayRect, brush.get());

		BLENDFUNCTION blend{};
		blend.BlendOp = AC_SRC_OVER;
		blend.SourceConstantAlpha = static_cast<BYTE>(std::round(255.0 * opacity));

		AlphaBlend(
			targetDc,
			videoPosX,
			videoPosY,
			renderWidth,
			renderHeight,
			overlayDc.get(),
			0,
			0,
			1,
			1,
			blend);
	}

	void drawDamageFlashOverlay(
		HDC targetDc,
		int videoPosX,
		int videoPosY,
		int renderWidth,
		int renderHeight) noexcept
	{
		if (g_playerLife.damageFlashSeconds > 0.0) {
			drawTint(targetDc, videoPosX, videoPosY, renderWidth, renderHeight, RGB(255, 0, 0), g_playerLife.damageFlashOpacity());
		}
	}

	void drawPlayerDeathOverlay(
		HDC targetDc,
		int videoPosX,
		int videoPosY,
		int renderWidth,
		int renderHeight) noexcept
	{
		const auto opacity = g_playerLife.deathOverlayOpacity();
		if (!targetDc || opacity <= 0.0 || renderWidth <= 0 || renderHeight <= 0) {
			return;
		}

		MemoryDcHandle overlayDc(CreateCompatibleDC(targetDc));
		if (!overlayDc) {
			return;
		}

		BitmapHandle overlayBitmap(CreateCompatibleBitmap(targetDc, 1, 1));
		if (!overlayBitmap) {
			return;
		}

		SelectObjectScope selectBitmap(overlayDc.get(), overlayBitmap.get());
		RECT overlayRect{ 0, 0, 1, 1 };
		BrushHandle redBrush(CreateSolidBrush(RGB(170, 0, 0)));
		if (!redBrush) {
			return;
		}
		FillRect(overlayDc.get(), &overlayRect, redBrush.get());

		BLENDFUNCTION blend{};
		blend.BlendOp = AC_SRC_OVER;
		blend.SourceConstantAlpha =
			static_cast<BYTE>(std::round(255.0 * opacity));
		AlphaBlend(
			targetDc,
			videoPosX,
			videoPosY,
			renderWidth,
			renderHeight,
			overlayDc.get(),
			0,
			0,
			1,
			1,
			blend);
	}

	int normalizeRay(int ray, const Player& player) noexcept
	{
		ray %= player.deg360();
		return ray < 0 ? ray + player.deg360() : ray;
	}

	bool playerMovementHitsObstacle(
		double previousX,
		double previousY,
		double destinationX,
		double destinationY) noexcept
	{
		if (!g_player || !theWorldMap) {
			return false;
		}

		const auto playerRadius = maxDouble(
			4.0,
			(std::min)(theWorldMap->getCellDx(), theWorldMap->getCellDy()) / 8.0);
		// The guide moves out of the way. It never stops the player, not even in a corner.
		return g_sceneSprites.bodyBlocksPlayer({ previousX, previousY }, { destinationX, destinationY }, playerRadius,
			g_sceneSprites.get(g_guide.spriteIndex()));
	}

	Player::Cell movePlayerRespectingDestructibleProps(int offset, int degrees = 0)
	{
		if (!g_player || !theWorldMap) {
			return 0;
		}

		auto& player = *g_player;
		const auto previousPosition = player.getPosition();
		const auto destinationCell = player.moveTo(offset, *theWorldMap, degrees);
		const auto destinationPosition = player.getPosition();
		if (!playerMovementHitsObstacle(
			previousPosition.first,
			previousPosition.second,
			destinationPosition.first,
			destinationPosition.second)) {
			softenStep(player, *theWorldMap, previousPosition);
			return destinationCell;
		}

		player.setPos(previousPosition);
		const auto row = player.getRow(theWorldMap->getCellDy());
		const auto column = player.getCol(theWorldMap->getCellDx());
		return row >= 0 && column >= 0
			&& row < theWorldMap->getRowCount()
			&& column < theWorldMap->getColCount()
			? (*theWorldMap)[row][column]
			: 0;
	}

	void syncWorldDoorKeyring()
	{
		if (theWorldMap) {
			theWorldMap->setDoorKeyring(g_playerKit.keys);
		}
	}

	bool isValidSpriteIndex(size_t spriteIndex) noexcept
	{
		return spriteIndex != kInvalidSpriteIndex
			&& g_player
			&& spriteIndex < g_sceneSprites.all().size();
	}


	void updatePlayerPropViewLift() noexcept
	{
		if (!g_player || !theWorldMap || g_lifts.shaking() || g_lifts.ride()) {
			return;
		}

		easeViewHeight(*g_player, *theWorldMap, g_sceneSprites, g_combat);
	}

	std::shared_ptr<Texture> loadHudImage(const std::string& file)
	{
		return fileExists(file) ? loadTextureFromFile(file, 0, 0) : nullptr;
	}

	GdiHologramTools g_hologramTools{ [](const std::string& file) {
		return loadHudImage(joinPath(currentWorldAssetBaseDir(), file));
	} };

	const Texture* keyHudTextureForId(const std::string& keyId)
	{
		return g_hudImages.key(keyId, currentWorldAssetBaseDir(), loadHudImage);
	}

	const Texture* currentPortrait()
	{
		return g_hudImages.portrait(g_playerLife.stats.health / maxDouble(1.0, g_playerLife.stats.maxHealth));
	}

	MinimapView currentMinimapView()
	{
		return { *theWorldMap, *g_player, g_sceneSprites, g_combat, g_playerKit, g_lifts, g_activeLayerId };
	}

	GameProgress currentProgress()
	{
		return { *g_player, *theWorldMap, g_sceneSprites, g_combat, g_playerLife, g_playerKit, g_arsenal };
	}

	int completionPercent(int done, int total) noexcept
	{
		if (total <= 0) {
			return 100;
		}

		return clampInt(
			static_cast<int>(std::round(
				static_cast<double>(done) * 100.0 / static_cast<double>(total))),
			0,
			100);
	}

	void saveAutoCheckpoint(bool announce) noexcept
	{
		if (!g_player || g_playerLife.stats.health <= 0.0
			|| !g_playerLife.alive() || g_gameCompleted) {
			return;
		}

		g_autoCheckpoint = GameCheckpoint::take(g_activeLayerId, currentProgress());
		if (announce) {
			pushEventMessage("Recovery data secured");
		}
	}

	std::filesystem::path settingsDirectory()
	{
		const auto* localAppData = std::getenv("LOCALAPPDATA");
		const auto base = localAppData != nullptr && *localAppData != '\0'
			? std::string(localAppData)
			: g_currentWorldDir;
		const auto directory = std::filesystem::path(base) / (g_gameInfo ? g_gameInfo->saves : "nuRCADE");
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		return directory;
	}

	void chooseLanguage(Language choice)
	{
		setLanguage(choice);
		writeLanguage(settingsDirectory(), choice);
		rebuildMenus();
	}

	Language startLanguage(const std::optional<Language>& asked)
	{
		const bool italian = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN;
		return asked ? *asked : readLanguage(settingsDirectory(), italian ? "it" : "en");
	}

	std::filesystem::path savedGameFile()
	{
		return settingsDirectory() / "savegame.json";
	}

	std::string leaderboardFilePath()
	{
		const auto file = settingsDirectory() / "leaderboard.json";
		std::error_code error;
		// Earlier versions forgot the separators.
		if (!g_gameInfo && !std::filesystem::exists(file, error)) {
			const auto old = file.parent_path().parent_path().string() + "nuRCADEleaderboard.json";
			std::filesystem::rename(old, file, error);
		}
		return file.string();
	}

	void restoreAutoCheckpoint() noexcept
	{
		if (!g_autoCheckpoint.valid || !g_player) {
			g_playerLife.stats.health = maxDouble(
				1.0,
				g_playerLife.stats.maxHealth * 0.35);
			g_playerLife.revive();
			return;
		}

		if (!g_autoCheckpoint.layerId.empty()
			&& g_autoCheckpoint.layerId != g_activeLayerId) {
			g_activeLayerId = g_autoCheckpoint.layerId;
			if (!SwitchToActiveLayer(nullptr, true)) {
				return;
			}
		}

		g_guide.stopPlaying();
		g_autoCheckpoint.restore(currentProgress(), g_guide.spriteIndex());
		g_companion.rejoin();
		g_playerLife.stats.health = clampDouble(
			g_playerLife.stats.health,
			1.0,
			maxDouble(1.0, g_playerLife.stats.maxHealth));
		g_playerLife.damageFlashSeconds = 0.0;
		g_playerLife.revive();
		g_resetSimulationClock = true;
		pushEventMessage(g_playerLife.unlimitedAttempts ? "Back at the start of " + g_lifts.displayName(g_autoCheckpoint.layerId) : "Recovery data restored");
	}

	void announcePlayerDeath()
	{
		pushEventMessage("Energy depleted");
	}

	void updatePlayerLifeState(double deltaSeconds)
	{
		if (g_gameCompleted) {
			return;
		}

		switch (g_playerLife.update(deltaSeconds)) {
		case PlayerLife::Event::None:
			break;
		case PlayerLife::Event::RespawnDue:
			restoreAutoCheckpoint();
			break;
		case PlayerLife::Event::GameOver:
			pushEventMessage("No recovery attempts remaining");
			break;
		}
	}

	void updateGameCompletionState() noexcept
	{
		if (g_gameCompleted || !g_player || !theWorldMap) {
			return;
		}

		const auto& plan = g_mission.plan();
		// The player may walk about while the last enemies fall.
		const auto state = g_purged || g_endingHeard ? GoalState::Reached : g_mission.goalState(g_activeLayerId,
			g_player->getRow(theWorldMap->getCellDy()),
			g_player->getCol(theWorldMap->getCellDx()), g_playerKit, g_combat);
		if (state != GoalState::Reached) {
			const bool locked = state == GoalState::Locked;
			if (locked && !g_goalLocked) {
				pushEventMessage(lockedGoalMessage(plan, g_mission.stats(g_combat)));
			}
			g_goalLocked = locked;
			return;
		}

		if (plan.purge && !g_purged) {
			g_purged = true;
			g_combat.startPurge(currentActorScene());
			if (!plan.purgeSound.empty()) playWorldSoundEffect(plan.purgeSound.c_str());
			pushEventMessage(plan.purgeMessage);
		}
		if (plan.endingSeconds > 0.0 && !g_endingHeard) {
			g_endingHeard = true;
			g_combat.startTruce(plan.endingSeconds);
			if (!plan.endingSound.empty()) playWorldSoundEffect(plan.endingSound.c_str());
			pushEventMessage(plan.endingMessage);
		}
		if (g_combat.purging() || g_combat.truce()) {
			return;
		}

		g_gameCompleted = true;
		g_missionSummary.begin(g_mission.stats(g_combat), g_missionElapsedSeconds, leaderboardFilePath(),
			{ plan.completionTitle, plan.nextWorld.empty() ? std::string() : plan.nextWorldPrompt,
				g_campaign.score, g_campaign.seconds });
		if (!g_gameCompletedMessageShown) {
			pushEventMessage("Mission complete");
			g_gameCompletedMessageShown = true;
		}
	}

	void updateSavePointPanelInput()
	{
		if (!g_savePoints.panel().visible) {
			return;
		}

		const bool enterPressed = pollKey(VK_RETURN);
		const bool escapePressed = pollKey(VK_ESCAPE);
		if (escapePressed && !g_savePointEscapeWasPressed) {
			g_savePoints.cancel();
			g_escapeConsumedByOverlay = true;
			pushEventMessage("Recovery cancelled");
		}
		else if (enterPressed && !g_savePointEnterWasPressed) {
			saveAutoCheckpoint(true);
			g_savePoints.confirm();
		}

		g_savePointEnterWasPressed = enterPressed;
		g_savePointEscapeWasPressed = escapePressed;
	}

	// Once in every level, because a new level clears the messages.
	void reportSilentOutput()
	{
		const bool silent = (g_backgroundMusicEnabled || g_soundEffectsEnabled) && AudioMixer::instance().silent();
		if (!silent) {
			g_silenceReported = false;
		}
		else if (!g_silenceReported) {
			g_silenceReported = true;
			// Not spoken: nobody would hear it.
			addEvent(g_eventLog, "No sound: Windows does not open the audio output", GetTickCount64());
		}
	}

	void updateSavePointInteraction()
	{
		if (!g_player || !theWorldMap
			|| !g_playerLife.alive() || g_playerLife.unlimitedAttempts
			|| g_playerLife.gameOver || g_gameCompleted) {
			return;
		}

		if (g_savePoints.update(*g_player, *theWorldMap, g_sceneSprites, g_combat,
			g_playerKit, g_arsenal, g_mission.stats(g_combat).killedEnemies)) {
			pushEventMessage("Recovery station ready");
		}
		if (!g_savePoints.panel().visible) {
			g_savePointEnterWasPressed = false;
			g_savePointEscapeWasPressed = false;
		}
	}

	void updatePlayerPickups()
	{
		if (!g_player || !theWorldMap) {
			return;
		}

		for (const auto& notice : collectPickups(*g_player, *theWorldMap, g_sceneSprites,
			g_combat, g_playerLife, g_playerKit, g_arsenal)) {
			playWorldSoundEffect(notice.sound);
			pushEventMessage(notice.message);
			if (const auto* recording = g_mission.recording(notice.recording)) {
				if (g_playerKit.addKey(recording->keyId)) {
					theWorldMap->setDoorKeyring(g_playerKit.keys);
				}
				g_guide.play(*recording, notice.spriteIndex);
			}
		}
	}

	void fillRect(HDC hdc, const RECT& rect, COLORREF color) noexcept
	{
		BrushHandle brush(CreateSolidBrush(color));
		if (brush) {
			FillRect(hdc, &rect, brush.get());
		}
	}

	void drawTextLine(
		HDC hdc,
		int x,
		int y,
		const std::string& text,
		COLORREF color)
	{
		SetBkMode(hdc, TRANSPARENT);
		SetTextColor(hdc, color);
		const auto shown = wideText(translated(text));
		TextOutW(hdc, x, y, shown.c_str(), static_cast<int>(shown.size()));
	}

	std::string formatDouble(double value, int decimals)
	{
		char buffer[64] = { 0 };
		std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
		return buffer;
	}

	int cameraFacingDegrees(const Player& player) noexcept
	{
		const auto ray = normalizeRay(
			player.getAlpha() + player.degHalfVisual(),
			player);
		return static_cast<int>(
			std::round(
				static_cast<double>(ray) * 360.0
				/ static_cast<double>(player.deg360()))) % 360;
	}

	HudRect toHudRect(const RECT& rect) noexcept
	{
		return { rect.left, rect.top, rect.right, rect.bottom };
	}

	// The panels that wait for an answer.
	void drawHudPanels(HDC hdc, const RECT& viewport)
	{
		GdiHudCanvas canvas(hdc);
		g_liftButtons = drawLiftPanel(canvas, toHudRect(viewport), g_lifts, g_playerKit, g_activeLayerId);
		if (g_savePoints.panel().visible) {
			drawSavePointPanel(canvas, toHudRect(viewport));
		}
		if (g_missionStatusOpen && !g_gameCompleted && g_playerLife.alive()) {
			drawMissionStatus(canvas, toHudRect(viewport), g_mission.plan(), g_mission.stats(g_combat));
		}
	}

	void drawHudInventoryIcons(
		HDC hdc,
		int contentLeft,
		int& cursorY,
		int contentWidth) noexcept
	{
		if (!hdc || contentWidth <= 44) {
			return;
		}

		const auto muted = RGB(126, 132, 142);
		const auto label = RGB(255, 220, 88);
		constexpr auto kNormalBorder = hudRgb(76, 84, 96);
		constexpr auto kActiveBorder = hudRgb(255, 205, 82);
		GdiHudCanvas canvas(hdc);

		drawTextLine(hdc, contentLeft, cursorY, "KEYS", label);
		if (g_playerKit.keys.empty()) {
			drawTextLine(hdc, contentLeft + 48, cursorY, "none", muted);
			cursorY += 24;
		}
		else {
			const auto slotSize = 34;
			const auto gap = 6;
			auto x = contentLeft;
			auto y = cursorY + 18;
			for (const auto& keyId : g_playerKit.keys) {
				if (x != contentLeft && x + slotSize > contentLeft + contentWidth) {
					x = contentLeft;
					y += slotSize + gap;
				}

				RECT slot{ x, y, x + slotSize, y + slotSize };
				drawHudKey(canvas, toHudRect(slot), keyId, keyHudTextureForId(keyId));
				x += slotSize + gap;
			}
			cursorY = y + slotSize + 12;
		}

		drawTextLine(hdc, contentLeft, cursorY, "WEAPONS", label);
		const auto weaponSlotWidth = 58;
		const auto weaponSlotHeight = 42;
		const auto weaponGap = 7;
		auto weaponX = contentLeft;
		auto weaponY = cursorY + 18;
		auto visibleWeapons = 0;

		for (size_t index = 0; index < g_arsenal.entries().size(); ++index) {
			const auto& runtimeWeapon = g_arsenal.entries()[index];
			if (!runtimeWeapon.unlocked) {
				continue;
			}

			if (weaponX != contentLeft
				&& weaponX + weaponSlotWidth > contentLeft + contentWidth) {
				weaponX = contentLeft;
				weaponY += weaponSlotHeight + weaponGap;
			}

			const auto active = index == g_arsenal.activeIndex();
			RECT slot{
				weaponX,
				weaponY,
				weaponX + weaponSlotWidth,
				weaponY + weaponSlotHeight
			};
			drawHudSlot(canvas, toHudRect(slot), active ? kActiveBorder : kNormalBorder, active);

			if (const auto* texture = runtimeWeapon.weapon.idleFrame()) {
				drawHudSlotImage(canvas, toHudRect(slot), *texture);
			}

			drawTextLine(
				hdc,
				slot.left + 4,
				slot.top + 3,
				std::to_string(index + 1),
				active ? RGB(255, 232, 130) : RGB(170, 176, 186));

			weaponX += weaponSlotWidth + weaponGap;
			++visibleWeapons;
		}

		if (visibleWeapons == 0) {
			drawTextLine(hdc, contentLeft + 72, cursorY, "none", muted);
			cursorY += 24;
		}
		else {
			cursorY = weaponY + weaponSlotHeight + 16;
		}
	}

	GuideScene guideScene()
	{
		return { *g_player, *theWorldMap, g_sceneSprites, g_combat, g_playerLife, g_playerKit, g_arsenal,
			g_mission, g_lifts, g_activeLayerId,
			g_openGLRenderer && !g_gameCompleted, // Can project.
			g_actorSounds.speechSecondsRemaining > 0, // Talking.
			g_companion.talking(), &g_hologramTools };
	}

	// Worlds with lives show those instead.
	std::string missionHudLine()
	{
		if (!g_playerLife.unlimitedAttempts) {
			return {};
		}
		return missionProgress(g_mission.stats(g_combat));
	}

	void openBriefing()
	{
		if (g_mission.plan().briefing.empty()) {
			return;
		}
		g_briefingOpen = true;
		if (g_guideSpeechEnabled) {
			g_textToSpeechPlayer.speak(spokenBriefing(g_mission.plan()));
		}
	}

	void closeBriefing()
	{
		if (g_briefingOpen) {
			g_briefingOpen = false;
			g_textToSpeechPlayer.stop();
		}
	}

	void toggleMissionStatus()
	{
		if (g_mission.hasStatus() && !g_landingIntro && !g_briefingOpen && !g_gameCompleted) {
			g_missionStatusOpen = !g_missionStatusOpen;
		}
	}

	void toggleGuideProjection()
	{
		if (!g_openGLRenderer || !g_guide.present() || !g_playerLife.alive() || g_gameCompleted) return;
		if (g_playerKit.mapUnlocked) {
			g_guide.toggleProjection();
		}
		else {
			pushEventMessage("Find a computer to unlock the map");
		}
	}

	void switchFlashlight()
	{
		if (!g_openGLRenderer || g_landingIntro || g_briefingOpen || !g_playerLife.alive() || g_gameCompleted) return;
		if (g_playerKit.switchFlashlight()) {
			playWorldSoundEffect(kFlashlightSound);
		}
		else {
			pushEventMessage(g_playerKit.missingLight());
		}
	}

	HudView currentHudView()
	{
		std::string performance;
		if (g_showPerfHud) {
			char text[64];
			std::snprintf(text, sizeof(text), "FPS %.0f  (%.2f ms)", g_frameStats.fps, g_frameStats.frameMs);
			performance = text;
		}
		const bool guided = !g_guide.label().empty();
		return {
			.minimap = currentMinimapView(),
			.mapProjected = g_guide.mapIsProjected(),
			.life = g_playerLife,
			.arsenal = g_arsenal,
			.events = g_eventLog,
			.nowMs = GetTickCount64(),
			.keyImage = keyHudTextureForId,
			.portrait = currentPortrait(),
			.clock = g_virtualClock.text(),
			.objective = guided ? g_guide.label() : g_mission.objective(g_playerKit, g_lifts, g_combat),
			.guide = guided ? "Guide  |  " + g_guide.direction(*g_player, *theWorldMap) : std::string(),
			.performance = performance,
			.mission = missionHudLine()
		};
	}

	void drawPauseMenu(HDC hdc, int left, int top, int width, int height)
	{
		if (g_pauseMenu.isOpen()) {
			GdiHudCanvas canvas(hdc);
			g_pauseMenu.draw(canvas, { left, top, left + width, top + height });
		}
	}

	void drawRuntimeHud(
		HDC hdc,
		int videoPosX,
		int videoPosY,
		int clientWidth,
		int clientHeight,
		int renderWidth,
		int renderHeight,
		bool panoramic) noexcept
	{
		if (!hdc
			|| !g_player
			|| !theWorldMap
			|| clientWidth <= 0
			|| clientHeight <= 0
			|| renderWidth <= 0
			|| renderHeight <= 0) {
			return;
		}

		if (g_landingIntro) {
			const auto veil = g_landingIntro->veil();
			drawTint(hdc, videoPosX, videoPosY, renderWidth, renderHeight,
				RGB(veil.color[0], veil.color[1], veil.color[2]), veil.opacity);
			if (const auto* line = g_landingIntro->line()) {
				GdiHudCanvas canvas(hdc);
				drawSubtitle(canvas, { videoPosX, videoPosY, videoPosX + renderWidth, videoPosY + renderHeight },
					line->speaker, line->text);
			}
			const int state = SaveDC(hdc);
			SetTextColor(hdc, RGB(240, 244, 249));
			SetBkColor(hdc, RGB(15, 21, 29));
			SetBkMode(hdc, OPAQUE);
			SelectObject(hdc, GdiHudCanvas::font(HudFont::Small));
			RECT hint{ videoPosX + 16, videoPosY + renderHeight - 36,
				videoPosX + renderWidth - 16, videoPosY + renderHeight };
			const auto text = std::string(g_landingIntro->title()) + "  |  Enter to skip"
				+ (std::filesystem::exists(savedGameFile()) ? "  |  P, then L: load the saved game" : "");
			DrawTextW(hdc, wideText("  " + translated(text) + "  ").c_str(), -1, &hint, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
			if (state) {
				RestoreDC(hdc, state);
			}
			return;
		}

		SelectObjectScope fontSelect(hdc, GdiHudCanvas::font(HudFont::Small));

		RECT viewport{
			videoPosX,
			videoPosY,
			videoPosX + renderWidth,
			videoPosY + renderHeight
		};

		PenHandle viewportPen(CreatePen(PS_SOLID, 1, RGB(95, 95, 95)));
		if (!panoramic && viewportPen) {
			SelectObjectScope penSelect(hdc, viewportPen.get());
			SelectObjectScope nullBrushSelect(hdc, GetStockObject(NULL_BRUSH));
			Rectangle(hdc, viewport.left, viewport.top, viewport.right, viewport.bottom);
		}

		if (g_briefingOpen) {
			GdiHudCanvas canvas(hdc);
			drawBriefing(canvas, toHudRect(viewport), g_mission.plan());
			if (panoramic) {
				return;
			}
		}
		else if (g_gameCompleted) {
			GdiHudCanvas canvas(hdc);
			g_missionSummary.draw(canvas, toHudRect(viewport));
		}
		else if (g_playerLife.gameOver || !g_playerLife.alive()) {
			GdiHudCanvas canvas(hdc);
			drawLifeMessage(canvas, toHudRect(viewport), g_playerLife);
		}

		if (g_fullscreen && GetTickCount64() < g_fullscreenHelpUntil) {
			const auto center = (viewport.left + viewport.right) / 2;
			GdiHudCanvas canvas(hdc);
			drawHudLabel(canvas, { center - 94, viewport.top + 10, center + 110, viewport.top + 38 },
				"Esc returns to window", hudRgb(245, 245, 245));
		}
		if (panoramic) {
			if (!g_gameCompleted && !g_playerLife.gameOver && g_playerLife.alive()) {
				GdiHudCanvas canvas(hdc);
				drawHud(canvas, toHudRect(viewport), currentHudView());
			}
			drawHudPanels(hdc, viewport);
			return;
		}

		const auto margin = 14;
		RECT rightPanel{
			videoPosX + renderWidth,
			videoPosY,
			videoPosX + clientWidth,
			videoPosY + clientHeight
		};
		if (rightPanel.right > rightPanel.left) {
			fillRect(hdc, rightPanel, RGB(10, 12, 15));
		}

		// Bottom teletype: a short rolling event log beneath the projection. The panel
		// also covers any aspect-ratio letterbox so no stale pixels show.
		RECT bottomPanel{
			videoPosX,
			videoPosY + renderHeight,
			videoPosX + renderWidth,
			videoPosY + clientHeight
		};
		if (bottomPanel.bottom > bottomPanel.top) {
			fillRect(hdc, bottomPanel, RGB(13, 15, 18));

			PenHandle topSeparator(CreatePen(PS_SOLID, 1, RGB(55, 58, 64)));
			if (topSeparator) {
				SelectObjectScope penSelect(hdc, topSeparator.get());
				MoveToEx(hdc, bottomPanel.left, bottomPanel.top, nullptr);
				LineTo(hdc, bottomPanel.right, bottomPanel.top);
			}

			if (theWorldMap->messageLog().enabled && !g_eventLog.empty()) {
				const auto maxLines = clampInt(theWorldMap->messageLog().maxLines, 1, 4);
				const size_t firstLine = g_eventLog.size() > static_cast<size_t>(maxLines)
					? g_eventLog.size() - static_cast<size_t>(maxLines)
					: 0;
				int lineY = bottomPanel.top + 8;
				for (size_t i = firstLine; i < g_eventLog.size(); ++i) {
					// Newest line brightest, older lines progressively dimmer (teletype feel).
					const auto fromNewest = static_cast<int>(g_eventLog.size() - 1 - i);
					const BYTE shade = static_cast<BYTE>((std::max)(120, 235 - fromNewest * 32));
					drawTextLine(
						hdc,
						bottomPanel.left + margin,
						lineY,
						"> " + g_eventLog[i].text,
						RGB(shade, shade, shade));
					lineY += EVENT_LOG_LINE_HEIGHT;
				}
			}
		}

		PenHandle separatorPen(CreatePen(PS_SOLID, 1, RGB(55, 58, 64)));
		if (separatorPen && rightPanel.right > rightPanel.left) {
			SelectObjectScope penSelect(hdc, separatorPen.get());
			MoveToEx(hdc, rightPanel.left, videoPosY, nullptr);
			LineTo(hdc, rightPanel.left, videoPosY + clientHeight);
		}

		const auto rightPanelWidth =
			static_cast<int>(rightPanel.right - rightPanel.left);
		const auto minimapSize = (std::min)(
			(std::max)(84, rightPanelWidth - margin * 2),
			(std::max)(84, (std::min)(renderHeight / 2, 356)));
		const auto minimapTop = rightPanel.top + margin;
		if (rightPanelWidth >= minimapSize + margin * 2) {
			const auto minimapLeft = rightPanel.left + margin;
			if (g_playerKit.mapUnlocked) {
				drawTextLine(
					hdc,
					minimapLeft,
					minimapTop + minimapSize + 10,
					"MAP",
					RGB(255, 220, 88));
				{
					GdiHudCanvas canvas(hdc);
					drawMinimap(canvas, minimapLeft, minimapTop, minimapSize, currentMinimapView());
				}
				drawTextLine(
					hdc,
					minimapLeft + 42,
					minimapTop + minimapSize + 10,
					"DOORS",
					RGB(236, 112, 54));
				drawTextLine(
					hdc,
					minimapLeft + 104,
					minimapTop + minimapSize + 10,
					"LIFTS",
					RGB(160, 130, 245));
				if (g_playerKit.mapShowsActors) {
					drawTextLine(
						hdc,
						minimapLeft + 164,
						minimapTop + minimapSize + 10,
						"HOSTILES",
						RGB(255, 145, 72));
					drawTextLine(
						hdc,
						minimapLeft + 250,
						minimapTop + minimapSize + 10,
						"KEYS",
						RGB(250, 218, 74));
				}
			}
			else {
				RECT lockedMap{ minimapLeft, minimapTop, minimapLeft + minimapSize, minimapTop + minimapSize };
				fillRect(hdc, lockedMap, RGB(10, 12, 14));
				PenHandle lockedPen(CreatePen(PS_SOLID, 1, RGB(82, 88, 96)));
				if (lockedPen) {
					SelectObjectScope penSelect(hdc, lockedPen.get());
					SelectObjectScope nullBrushSelect(hdc, GetStockObject(NULL_BRUSH));
					Rectangle(hdc, lockedMap.left, lockedMap.top, lockedMap.right, lockedMap.bottom);
				}

				drawTextLine(
					hdc,
					minimapLeft + 12,
					minimapTop + minimapSize / 2 - 8,
					"MAP OFFLINE",
					RGB(125, 132, 142));
				drawTextLine(
					hdc,
					minimapLeft,
					minimapTop + minimapSize + 10,
					"FIND COMPUTER",
					RGB(255, 220, 88));
			}
		}

		const auto contentLeft = rightPanel.left + margin;
		if (rightPanelWidth < margin * 2 + 40) {
			return;  // right panel too narrow to host the status readouts
		}

		const auto healthPercent = clampDouble(
			g_playerLife.stats.health / maxDouble(1.0, g_playerLife.stats.maxHealth),
			0.0,
			1.0);

		// Stack the status readouts vertically in the right panel, below the map.
		int cursorY = minimapTop + minimapSize + 32;
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			g_playerLife.unlimitedAttempts ? missionHudLine()
				: "LIVES " + std::to_string(g_playerLife.livesRemaining),
			RGB(255, 220, 88));
		cursorY += 22;

		if (const auto* statusTexture = currentPortrait()) {
			const auto textureSize = static_cast<int>((std::min)(
				statusTexture->width(),
				statusTexture->height()));
			const auto statusSize = (std::min)(
				(std::min)(rightPanelWidth - margin * 2, 112),
				textureSize);
			RECT statusRect{
				contentLeft,
				cursorY,
				contentLeft + statusSize,
				cursorY + statusSize
			};
			GdiHudCanvas(hdc).picture(*statusTexture, toHudRect(statusRect));
			drawTextLine(hdc, statusRect.right + 12, cursorY + 6, "ENERGY", RGB(255, 220, 88));
			drawTextLine(
				hdc,
				statusRect.right + 12,
				cursorY + 26,
				formatDouble(g_playerLife.stats.health, 0)
				+ "/" + formatDouble(g_playerLife.stats.maxHealth, 0),
				RGB(245, 245, 245));
			cursorY = statusRect.bottom + 16;
		}
		else {
			drawTextLine(hdc, contentLeft, cursorY, "ENERGY", RGB(255, 220, 88));
			const auto healthBarTop = cursorY + 20;
			const auto healthBarWidth = (std::min)(220, rightPanelWidth - margin * 2);
			RECT healthBack{
				contentLeft,
				healthBarTop,
				contentLeft + healthBarWidth,
				healthBarTop + 14
			};
			fillRect(hdc, healthBack, RGB(48, 48, 48));
			RECT healthFill = healthBack;
			healthFill.right = healthFill.left
				+ static_cast<int>(std::round((healthBack.right - healthBack.left) * healthPercent));
			fillRect(
				hdc,
				healthFill,
				healthPercent > 0.35 ? RGB(186, 32, 42) : RGB(230, 140, 32));
			drawTextLine(
				hdc,
				contentLeft,
				healthBarTop + 20,
				formatDouble(g_playerLife.stats.health, 0)
				+ "/" + formatDouble(g_playerLife.stats.maxHealth, 0),
				RGB(245, 245, 245));
			cursorY = healthBarTop + 42;
		}

		drawHudInventoryIcons(
			hdc,
			contentLeft,
			cursorY,
			rightPanelWidth - margin * 2);

		const auto& player = *g_player;
		const auto xCell = static_cast<double>(player.getX())
			/ maxDouble(1.0, static_cast<double>(theWorldMap->getCellDx()));
		const auto yCell = static_cast<double>(player.getY())
			/ maxDouble(1.0, static_cast<double>(theWorldMap->getCellDy()));
		const auto facing = cameraFacingDegrees(player);
		const auto* weapon = g_arsenal.active();
		const auto weaponName =
			weapon != nullptr && !weapon->name().empty() ? weapon->name() : "none";

		const int lineStep = 20;
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			"POS " + formatDouble(xCell, 2) + ", " + formatDouble(yCell, 2),
			RGB(230, 230, 230));
		cursorY += lineStep;
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			"FACING " + std::to_string(facing) + " deg",
			RGB(230, 230, 230));
		cursorY += lineStep;
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			"WEAPON " + weaponName,
			RGB(230, 230, 230));
		cursorY += lineStep;

		if (weapon != nullptr && weapon->usesAmmo()) {
			drawTextLine(
				hdc,
				contentLeft,
				cursorY,
				"AMMO " + std::to_string(weapon->ammoInMagazine())
				+ "/" + std::to_string(weapon->totalAmmo()),
				weapon->ammoInMagazine() > 0 ? RGB(230, 230, 230) : RGB(255, 170, 70));
			cursorY += lineStep;
		}

		const auto completion = g_mission.stats(g_combat);
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			"KILLS "
			+ std::to_string(completion.killedEnemies)
			+ "/"
			+ std::to_string(completion.totalEnemies)
			+ " "
			+ std::to_string(completionPercent(
				completion.killedEnemies,
				completion.totalEnemies))
			+ "%",
			completion.totalEnemies > 0
			&& completion.killedEnemies >= completion.totalEnemies
			? RGB(150, 230, 150)
			: RGB(230, 230, 230));
		cursorY += lineStep;
		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			"KEYS "
			+ std::to_string(completion.collectedKeys)
			+ "/"
			+ std::to_string(completion.totalKeys)
			+ " "
			+ std::to_string(completionPercent(
				completion.collectedKeys,
				completion.totalKeys))
			+ "%",
			completion.collectedKeys >= completion.totalKeys
			? RGB(150, 230, 150)
			: RGB(230, 230, 230));
		cursorY += lineStep;

		drawTextLine(
			hdc,
			contentLeft,
			cursorY,
			std::string("FX ") + (g_soundEffectsEnabled ? "ON" : "OFF")
			+ "  TTS " + g_textToSpeechPlayer.backendName()
			+ (g_playerLife.immortal ? "  IMMORTAL" : ""),
			g_playerLife.immortal ? RGB(255, 210, 80) : RGB(230, 230, 230));
		cursorY += lineStep;

		if (!g_activeLayerId.empty()) {
			const auto layerText = g_lifts.ride()
				? "LAYER " + g_activeLayerId + " -> " + g_lifts.ride()->transition.toLayer
				: "LAYER " + g_activeLayerId;
			drawTextLine(
				hdc,
				contentLeft,
				cursorY,
				layerText,
				g_lifts.ride() ? RGB(255, 190, 72) : RGB(230, 230, 230));
			cursorY += lineStep;
		}

		drawTextLine(hdc, contentLeft, cursorY, "TIME " + g_virtualClock.text(), RGB(230, 230, 230));
		cursorY += lineStep;

		drawHudPanels(hdc, viewport);

		// Performance readout (toggle with F6): smoothed FPS and per-phase
		// frame-time breakdown. ren = engine render, prs = present (GDI blit),
		// hud = this overlay (one frame behind), upd = input + actor AI.
		if (g_showPerfHud) {
			cursorY += 8;
			char perf[96];
			std::snprintf(perf, sizeof(perf), "FPS %.0f  (%.2f ms)",
				g_frameStats.fps, g_frameStats.frameMs);
			drawTextLine(hdc, contentLeft, cursorY, perf,
				g_frameStats.fps >= 60.0 ? RGB(150, 230, 150) : RGB(255, 200, 90));
			cursorY += lineStep;
			std::snprintf(perf, sizeof(perf), "upd %.2f  ren %.2f",
				g_frameStats.updateMs, g_frameStats.renderMs);
			drawTextLine(hdc, contentLeft, cursorY, perf, RGB(185, 195, 205));
			cursorY += lineStep;
			std::snprintf(perf, sizeof(perf), "prs %.2f  hud %.2f",
				g_frameStats.presentMs, g_frameStats.hudMs);
			drawTextLine(hdc, contentLeft, cursorY, perf, RGB(185, 195, 205));
		}
	}
}


/* -------------------------------------------------------------------------- */

static void ToggleFullscreen(HWND window)
{
	constexpr UINT frameChanged = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE;
	if (g_fullscreen) {
		SetWindowLongPtr(window, GWL_STYLE, g_windowedStyle);
		SetMenu(window, g_windowedMenu);
		g_windowedMenu = nullptr;
		g_fullscreen = false;
		g_fullscreenHelpUntil = 0;
		SetWindowPlacement(window, &g_windowedPlacement);
		SetWindowPos(window, nullptr, 0, 0, 0, 0, frameChanged | SWP_NOMOVE | SWP_NOSIZE);
		DrawMenuBar(window);
		return;
	}

	MONITORINFO info{ sizeof(MONITORINFO) };
	const auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
	if (!GetMonitorInfo(monitor, &info) || !GetWindowPlacement(window, &g_windowedPlacement)) {
		return;
	}

	g_windowedStyle = GetWindowLongPtr(window, GWL_STYLE);
	g_windowedMenu = GetMenu(window);
	if (!SetMenu(window, nullptr)) {
		g_windowedMenu = nullptr;
		return;
	}
	g_fullscreen = true;
	g_fullscreenHelpUntil = GetTickCount64() + kFullscreenHelpMs;
	SetWindowLongPtr(window, GWL_STYLE,
		(g_windowedStyle & ~(WS_OVERLAPPEDWINDOW | WS_BORDER)) | WS_POPUP);
	const auto& bounds = info.rcMonitor;
	if (!SetWindowPos(window, nullptr, bounds.left, bounds.top,
		bounds.right - bounds.left, bounds.bottom - bounds.top, frameChanged)) {
		ToggleFullscreen(window);
	}
}


/* -------------------------------------------------------------------------- */

namespace {

	void loadWorldRules(
		const std::string& worldPath, const nlohmann::json& document)
	{
		g_lifts.load(document);
		g_mission.load(worldPath, document, g_combat.difficulty);
		g_playerLife.unlimitedAttempts = g_mission.plan().restartOnDeath;
		if (!document.is_object()) {
			return;
		}

		if (!document.contains("layers")) {
			g_activeLayerId.clear();
			return;
		}

		if (g_activeLayerId.empty()) {
			g_activeLayerId = readJsonString(document, "startLayer", std::string());
		}

		if (g_activeLayerId.empty()) {
			g_activeLayerId = readJsonString(document, "activeLayer", std::string());
		}

		if (g_activeLayerId.empty()
			&& document["layers"].is_array()
			&& !document["layers"].empty()
			&& document["layers"].front().is_object()) {
			g_activeLayerId =
				readJsonString(document["layers"].front(), "id", std::string());
		}
	}
}

static
bool SetupWorld(ProjectAssets& assets, const std::string& worldPath,
	const std::string& worldDir,
	const SceneLoader::Scene* scene,
	const std::string& projectDir,
	const std::string& layerId = std::string(),
	const SceneLoader::PlayerStart* playerStartOverride = nullptr,
	bool preservePlayerStats = false)
{
	g_combat.clear();
	g_guide.enterLevel();
	g_companion.enterLevel(g_sceneSprites);
	g_eventLog.clear();
	g_silenceReported = false;
	if (!preservePlayerStats) {
		g_guide.forgetTips();
		g_guide.stopPlaying();
		g_hologramTools.forgetPictures();
		g_purged = false;
		g_endingHeard = false;
		g_playerKit.forgetMap();
		g_hudImages.forgetKeys();
	}

	auto worldMap = std::make_unique<WorldMap>();

	auto camera = std::make_unique<Player>(0, 0, VISUAL_DEGREE, PROJ_X_RES, PROJ_Y_RES);
	camera->setPos(
		make_pair<int, int>(CELL_SIZE * CAMERA_CEL_COL_POS,
			CELL_SIZE * CAMERA_CEL_ROW_POS)
	);

	const bool worldIsJson = endsWithIgnoreCase(worldPath, ".world.json")
		|| endsWithIgnoreCase(worldPath, ".json");
	if (!worldIsJson) {
		showMessage(
			g_hWnd,
			("Unsupported world format:\n" + worldPath
				+ "\nOnly JSON world files are supported.").c_str(),
			g_szAppTitle,
			MB_OK | MB_ICONERROR);
		return false;
	}

	WorldJsonLoader jsonLoader;
	const auto loadResult = jsonLoader.loadFromDocument(assets.world(), *worldMap, layerId);
	if (!loadResult.success) {
		std::string message = "Failed to load world JSON: " + worldPath;
		for (const auto& error : loadResult.errors) {
			message += "\n";
			message += error;
		}

		showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	if (loadResult.version == 3 && !g_openGLRenderer) {
		showMessage(g_hWnd, "Version 3 worlds require OpenGL.", g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	if (!loadResult.activeLayerId.empty()) {
		g_activeLayerId = loadResult.activeLayerId;
	}

	if (playerStartOverride != nullptr) {
		worldMap->setPlayerStartCell(
			playerStartOverride->xCell,
			playerStartOverride->yCell,
			playerStartOverride->facingDegrees);
	}
	else if (scene != nullptr && scene->hasPlayerStart) {
		worldMap->setPlayerStartCell(
			scene->playerStart.xCell,
			scene->playerStart.yCell,
			scene->playerStart.facingDegrees);
	}

	if (worldMap->hasPlayerStart()) {
		const auto& playerStart = worldMap->getPlayerCellPos();
		camera->setPos(make_pair<int, int>(
			static_cast<int>(playerStart.first * worldMap->getCellDx()),
			static_cast<int>(playerStart.second * worldMap->getCellDy())));
		camera->faceDegrees(worldMap->getPlayerFacingDegrees());
	}

	g_goalLocked = true; // Whoever arrives by train is already on board.
	if (!preservePlayerStats) {
		g_playerLife.restart();
		g_missionElapsedSeconds = 0.0;
		g_missionSummary = {};
		g_gameCompleted = false;
		g_gameCompletedMessageShown = false;
		g_savePoints.reset();
		g_missionStatusOpen = false;
	}

	if (!preservePlayerStats && scene != nullptr) {
		g_playerLife.stats.maxHealth =
			maxDouble(1.0, scene->playerStats.maxHealth);
		g_playerLife.stats.health = clampDouble(
			scene->playerStats.health,
			0.0,
			g_playerLife.stats.maxHealth);
	}

	const auto& textureList = worldMap->getTextureList();

	auto hasImageExtension = [](const std::string& image) {
		const auto dot = image.find_last_of('.');
		if (dot == std::string::npos) {
			return false;
		}

		auto extension = image.substr(dot);
		std::transform(extension.begin(), extension.end(), extension.begin(),
			[](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
		return extension == ".bmp" || extension == ".png" || extension == ".jpg";
		};

	auto loadTextureRelative = [&assets, &worldDir, &hasImageExtension](const std::string& image,
		const int dx = CELL_SIZE,
		const int dy = CELL_SIZE,
		const char* ext = ".bmp")
		{
			std::string image_name = worldDir;
			image_name += image;
			if (!hasImageExtension(image_name)) {
				image_name += ext;
			}

			return assets.texture(image_name, dx, dy);
		};

	auto loadTextureFromPath = [&assets](const std::string& fullPath,
		const int dx, const int dy)
		{
			return assets.texture(fullPath, dx, dy);
		};

	std::size_t loadedTextures = 0;
	for (const auto& item : textureList) {
		reportLoading(0.4 + 0.4 * loadedTextures++ / textureList.size(), "Loading textures");
		const auto key = stoi(item.first, 0, 16);
		const bool nativeSize = (key == MapCell::TRANSPARENT_TEXTURE_KEY && worldMap->panorama360())
			|| worldMap->usesSurfaceTexture(key) || worldMap->usesModelTexture(key) || (key != 0 && key == worldMap->solarSkyMask());
		const auto size = nativeSize ? 0 : CELL_SIZE;
		worldMap->applyTextureToPanel(key, loadTextureRelative(item.second, size, size));
	}

#define SKY_BMP_RESOURCE "clouds"

	if (!worldMap->getTexture(MapCell::TRANSPARENT_TEXTURE_KEY)) {
		worldMap->applyTextureToPanel(
			MapCell::TRANSPARENT_TEXTURE_KEY,
			loadTextureRelative(SKY_BMP_RESOURCE, PROJ_X_RES, PROJ_Y_RES)
		);
	}

	SpriteCollection sceneSprites;
	g_player = std::move(camera);
	g_arsenal = {};

	if (scene == nullptr) {
		std::vector<SpriteFrame> spriteViews;
		for (int view = 0; view < TEST_SPRITE_VIEW_COUNT; ++view) {
			const auto textureKey =
				static_cast<MapCell::TextureResourceKey>(TEST_SPRITE_TEXTURE_BASE + view);
			worldMap->applyTexture(
				textureKey,
				loadTextureRelative("sprite_test_" + std::to_string(view), 64, 64));
			spriteViews.push_back({ textureKey });
		}

		Sprite testSprite;
		testSprite.x = CELL_SIZE * 5.5;
		testSprite.y = CELL_SIZE * 4.5;
		testSprite.scale = CELL_SIZE;
		testSprite.transparentColor = makeColor(0, 0, 0);
		testSprite.frames = DirectionalSpriteFrames(std::move(spriteViews));

		sceneSprites.add(std::move(testSprite));
	}
	else {
		const auto looks = loadSpriteLooks(scene->spriteSets, {
			.directory = projectDir,
			.firstTextureKey = TEST_SPRITE_TEXTURE_BASE,
			.loadTexture = loadTextureFromPath,
			.reportProgress = [](double fraction) { reportLoading(0.8 + 0.12 * fraction, "Loading characters and objects"); },
			.reportError = [](const std::string& message) {
				showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
			}
		}, *worldMap);

		for (const auto& instance : scene->spriteInstances) {
			const auto spriteIndex = g_combat.spawn(
				instance, looks, *worldMap, sceneSprites, CELL_SIZE, worldPath, g_activeLayerId);
			if (spriteIndex && Guide::isGuide(instance)) {
				Guide::prepare(*sceneSprites.get(*spriteIndex), playerStartOverride, CELL_SIZE);
				g_guide.enterLevel(*spriteIndex);
			}
			if (spriteIndex && Companion::isCompanion(instance)) {
				g_companion.enterLevel(sceneSprites, *spriteIndex);
			}
		}

		reportLoading(0.92, "Loading weapons");
		g_arsenal.load(*scene, {
			.directory = projectDir,
			.loadTexture = loadTextureFromFile,
			.reportError = [](const std::string& message) {
				showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONWARNING);
			},
			.ammo = rulesOf(g_combat.difficulty).ammo
		});
	}

	theWorldMap = std::move(worldMap);
	g_combat.enterLevel(*theWorldMap, g_activeLayerId);
	g_sceneSprites = std::move(sceneSprites);
	g_sceneLighting = scene
		? OpenGLLighting{ scene->brightness, (std::max)(1.0, scene->depthShading) }
		: OpenGLLighting{ 1.0, 100.0 };
	g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
	g_softwareRenderer.reset();
	if (g_openGLRenderer) {
		g_openGLRenderer->invalidateWorld();
	}
	syncWorldDoorKeyring();
	g_resetSimulationClock = true;
	g_playerMovingThisFrame = false;
	g_playerLife.damageFlashSeconds = 0.0;
	g_soundEffectWarningShown = false;
	g_lastDoorEffectTimeMs = 0;
	g_lastDoorEffectRow = -1;
	g_lastDoorEffectColumn = -1;
	setBackgroundMusicFromScene(scene, worldDir.empty() ? projectDir : worldDir);
	g_hudImages.loadPortraits(worldDir.empty() ? projectDir : worldDir, loadHudImage);
	g_worldFormatVersion = loadResult.version;
	g_footsteps.reset();
	g_bundledFootstepDir = directoryOf(findBundledDemoFile("effects/footsteps/step-stone-1.ogg"));

	return true;
}

static
bool LoadDefaultWorldIntoEngine()
{
	if (g_openGLRenderer) {
		if (const auto path = findBundledDemoFile("school.world.json"); !path.empty()) {
			return LoadProjectOrWorldIntoEngine(path);
		}
	}
	constexpr auto classicWorld = "res/worlds/demo_embedded/demo.world.json";
	const auto path = findBundledDemoFile("demo.world.json");
	return LoadProjectOrWorldIntoEngine(path.empty() ? classicWorld : path);
}

static void cancelLandingIntro() noexcept
{
	if (g_landingIntro) {
		if (g_landingIntro->line()) {
			g_textToSpeechPlayer.stop();
		}
		g_landingIntro->silence();
		g_landingIntro.reset();
	}
}

// The level of the saved game has just been loaded.
static void resumeSavedGame(const SavedGame& saved)
{
	SavedGame::forWorld(saved.current, g_currentWorldPath).restore(currentProgress(), g_guide.spriteIndex());
	g_companion.rejoin();
	g_autoCheckpoint = SavedGame::forWorld(saved.recovery, g_currentWorldPath);
	g_playerLife.livesRemaining = saved.livesRemaining;
	g_playerLife.energyPointSeconds = saved.energyPointSeconds;
	g_missionElapsedSeconds = saved.missionSeconds;
	g_virtualClock.setHour(saved.hour);
	g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
	// The player may be inside a lift: its panel opens only after stepping out and in again.
	g_lifts.reset();
	g_lifts.cancelSelection();
	pushEventMessage("Saved game loaded");
}

static
bool LoadProjectIntoEngine(const std::string& projectPath)
{
	const auto loadingDifferentProject = g_currentProjectPath != projectPath;
	// At startup the screen is already there and outlives this function.
	std::unique_ptr<LoadingScreen, void (*)(LoadingScreen*)> ownScreen(nullptr, [](LoadingScreen*) { g_loadingScreen.reset(); });
	if (!g_loadingScreen && loadingDifferentProject && g_hWnd) {
		showLoadingScreen(g_hWnd);
		ownScreen.reset(g_loadingScreen.get());
	}
	reportLoading(0.08, "Reading the world");

	SceneLoader sceneLoader;
	ProjectAssets assets;
	std::ifstream projectInput(projectPath, std::ios::binary);
	assets.project = nlohmann::json::parse(projectInput, nullptr, false);
	if (assets.project.is_discarded()) {
		showMessage(g_hWnd, ("Cannot read project JSON: " + projectPath).c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}
	auto sceneResult = sceneLoader.loadFromDocument(
		assets.project, g_resuming ? g_resuming->current.layerId
			: loadingDifferentProject ? std::string{} : g_activeLayerId);
	if (!sceneResult.success) {
		std::string message = "Failed to load project file:\n" + projectPath;
		for (const auto& error : sceneResult.errors) {
			message += "\n";
			message += error;
		}

		showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	const auto projectDir = directoryOf(projectPath);
	std::string worldPath = looksLikeWorldJson(projectPath)
		? projectPath
		: std::string("res/worlds/demo_embedded/demo.world.json");
	std::string worldDir;
	if (!sceneResult.scene.worldFile.empty()) {
		worldPath = joinPath(projectDir, sceneResult.scene.worldFile);
		worldDir = directoryOf(worldPath);
	}
	else {
		worldDir = directoryOf(worldPath);
	}

	if (worldPath != projectPath) {
		std::ifstream worldInput(worldPath, std::ios::binary);
		assets.externalWorld = nlohmann::json::parse(worldInput, nullptr, false);
		if (!assets.externalWorld.is_object()) {
			showMessage(g_hWnd, ("Cannot read world JSON: " + worldPath).c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
			return false;
		}
	}
	const auto& worldDocument = assets.world();
	if (!g_openGLRenderer && worldDocument.contains("version") && worldDocument["version"] == 3) {
		showMessage(g_hWnd, "Version 3 worlds require OpenGL. Select OpenGL and open the world again.",
			g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	if (loadingDifferentProject) {
		g_activeLayerId.clear();
		g_combat.ledger = {};
		g_playerKit = {};
		g_autoCheckpoint = {};
		g_playerLife.revive();
		g_gameCompleted = false;
		g_gameCompletedMessageShown = false;
		g_pauseMenu.close();
	}
	if (g_resuming) {
		g_activeLayerId = g_resuming->current.layerId;
		g_combat.ledger = SavedGame::forWorld(g_resuming->current, worldPath).ledger;
		g_campaign = g_resuming->campaign;
	}

	reportLoading(0.35, "Building the world");
	loadWorldRules(worldPath, worldDocument);
	if (!g_activeLayerId.empty()) {
		sceneResult = sceneLoader.loadFromDocument(assets.project, g_activeLayerId);
		if (!sceneResult.success) {
			std::string message = "Failed to load project layer '"
				+ g_activeLayerId + "':\n" + projectPath;
			for (const auto& error : sceneResult.errors) {
				message += "\n";
				message += error;
			}

			showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
			return false;
		}
	}

	if (!loadingDifferentProject) {
		g_combat.syncActorStates(g_sceneSprites);
		g_combat.syncPropStates();
	}

	auto previousWorldMap = std::move(theWorldMap);
	auto previousPlayer = std::move(g_player);

	if (!SetupWorld(assets,
		worldPath,
		worldDir,
		&sceneResult.scene,
		projectDir,
		g_activeLayerId)) {
		theWorldMap = std::move(previousWorldMap);
		g_player = std::move(previousPlayer);
		return false;
	}

	if (loadingDifferentProject && g_campaign.weapons.entries.empty()) {
		g_virtualClock.reset(); // The time of day goes on inside a story.
		g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
	}
	// A world after a long journey says when it begins.
	if (const auto hour = readJsonDouble(worldDocument, "startHour", -1.0); loadingDifferentProject && !g_resuming && hour >= 0.0) {
		g_virtualClock.setHour(hour);
		g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
	}
	if (loadingDifferentProject && !g_campaign.weapons.entries.empty()) {
		if (!g_mission.plan().losesWeapons) {
			g_arsenal.restore(g_campaign.weapons);
		}
		g_playerKit.flashlight = g_campaign.flashlight;
		g_playerKit.flashlightOn = g_campaign.flashlightOn;
		g_playerKit.flashlightCharge = g_campaign.flashlightCharge;
	}
	cancelLandingIntro();
	closeBriefing();
	if (loadingDifferentProject && g_openGLRenderer && !g_resuming) {
		g_landingIntro = LandingIntro::create(worldDocument, *theWorldMap, *g_player);
	}

	g_projectAssets = std::move(assets);
	g_currentProjectPath = projectPath;
	g_currentWorldPath = worldPath;
	g_currentWorldDir = worldDir;
	const bool hadTranslation = hasTranslation();
	loadWorldTexts(worldDir);
	if (hasTranslation() != hadTranslation) {
		rebuildMenus();
	}
	g_currentProjectDir = projectDir;
	if (g_resuming) {
		resumeSavedGame(*g_resuming);
	}
	else {
		saveAutoCheckpoint(false);
	}
	if (loadingDifferentProject && !g_landingIntro && !g_resuming) {
		openBriefing();
	}
	configureDeveloperMenus();

	return true;
}

static void finishLandingIntro()
{
	const bool disembark = g_landingIntro->hasRamp() && !g_landingIntro->departs();
	g_landingIntro->setDown(g_sceneSprites);
	cancelLandingIntro();
	if (disembark) {
		pushEventMessage("Use the rear ramp to reach the rooftop.");
	}
	openBriefing();
}

static void updateLandingIntro(double deltaSeconds)
{
	g_instruments[InstrumentReadings::Time] += deltaSeconds;
	if (!g_landingIntro->advance(deltaSeconds, playWorldSoundEffect)) {
		finishLandingIntro();
		return;
	}
	if (const auto* line = g_landingIntro->startedLine(); line && line->voice && g_guideSpeechEnabled) {
		g_textToSpeechPlayer.speak(line->text, *line->voice);
	}
}

static
bool LoadProjectOrWorldIntoEngine(const std::string& path)
{
	return LoadProjectIntoEngine(path);
}

static void pauseGame()
{
	if (g_gameCompleted) {
		return;
	}
	std::string label;
	try {
		if (const auto saved = readSavedGame(savedGameFile())) {
			label = saved->label;
		}
		g_pauseMenu.open(label, g_gameInfo.has_value());
	}
	catch (const std::exception& error) {
		g_pauseMenu.open({}, g_gameInfo.has_value());
		g_pauseMenu.failed(error.what());
	}
}

static std::string savingRefusal()
{
	if (g_landingIntro) {
		return "Wait for the landing before saving.";
	}
	if (g_lifts.ride() || g_lifts.shaking()) {
		return "Wait for the end of the ride before saving.";
	}
	return g_gameCompleted || !g_playerLife.alive() || !g_player ? "The game cannot be saved now." : std::string();
}

static void saveGame()
{
	if (const auto refusal = savingRefusal(); !refusal.empty()) {
		g_pauseMenu.failed(refusal);
		return;
	}
	try {
		const SavedGame saved{
			.world = std::filesystem::absolute(g_currentProjectPath),
			.label = savedGameLabel(g_lifts.displayName(g_activeLayerId)),
			.difficulty = g_combat.difficulty,
			.hour = g_virtualClock.hours(),
			.missionSeconds = g_missionElapsedSeconds,
			.livesRemaining = g_playerLife.livesRemaining,
			.energyPointSeconds = g_playerLife.energyPointSeconds,
			.campaign = g_campaign,
			.current = SavedGame::withoutWorld(
				GameCheckpoint::take(g_activeLayerId, currentProgress()), g_currentWorldPath),
			.recovery = SavedGame::withoutWorld(g_autoCheckpoint, g_currentWorldPath)
		};
		writeSavedGame(savedGameFile(), saved);
		g_pauseMenu.saved(saved.label);
	}
	catch (const std::exception& error) {
		g_pauseMenu.failed(error.what());
	}
}

// Returns why it cannot be loaded, or nothing.
static std::string loadSavedGame()
{
	const auto difficulty = g_combat.difficulty;
	try {
		const auto saved = readSavedGame(savedGameFile());
		if (!saved) {
			throw std::runtime_error("There is no saved game yet.");
		}
		const auto world = saved->findWorld(
			g_currentWorldDir.empty() && g_gameInfo ? g_gameInfo->firstWorld.parent_path() : g_currentWorldDir).string();
		g_combat.difficulty = saved->difficulty;
		const auto previous = std::exchange(g_currentProjectPath, std::string()); // Loads even the same world again.
		g_resuming = &*saved;
		const bool loaded = LoadProjectIntoEngine(world);
		g_resuming = nullptr;
		if (!loaded) {
			g_currentProjectPath = previous;
			throw std::runtime_error("The saved game could not be loaded.");
		}
		return {};
	}
	catch (const std::exception& error) {
		g_resuming = nullptr;
		g_combat.difficulty = difficulty;
		return error.what();
	}
}

// Draws a screen that takes the place of the game.
template <typename Draw>
static void paintWindow(const Draw& draw)
{
	RECT client{};
	if (!GetClientRect(g_hWnd, &client) || client.right <= 0 || client.bottom <= 0) {
		return;
	}
	const auto window = GetDC(g_hWnd);
	{
		const std::unique_ptr<std::remove_pointer_t<HDC>, DcDeleter> memory(CreateCompatibleDC(window));
		const BitmapHandle bitmap(CreateCompatibleBitmap(window, client.right, client.bottom));
		if (memory && bitmap) {
			const auto previous = SelectObject(memory.get(), bitmap.get());
			{
				GdiHudCanvas canvas(memory.get());
				draw(canvas, HudRect{ 0, 0, client.right, client.bottom });
			}
			BitBlt(window, 0, 0, client.right, client.bottom, memory.get(), 0, 0, SRCCOPY);
			SelectObject(memory.get(), previous);
		}
	}
	ReleaseDC(g_hWnd, window);
}

// The map between the missions, and then what the player goes on to. Without a map, straight on.
static void showCampaignMap(std::optional<std::size_t> completed, std::function<void()> after)
{
	if (!completed || g_gameInfo->places.empty()) {
		after();
		return;
	}
	g_textToSpeechPlayer.stop();
	loadWorldTexts(g_gameInfo->directory);
	const auto& picture = g_gameInfo->map;
	g_campaignMap.open(*g_gameInfo, picture.empty() ? nullptr : loadTextureFromFile(picture.string(), 0, 0), *completed);
	g_afterCampaignMap = std::move(after);
}

static void leaveCampaignMap()
{
	if (g_campaignMap.press()) {
		g_campaignMap.close();
		std::exchange(g_afterCampaignMap, {})();
		// Loading time is not play time, and this key is not for the game.
		g_resetSimulationClock = true;
		g_savePointEnterWasPressed = g_savePointEscapeWasPressed = true;
	}
}

// Drops the game in progress.
static void openTitle()
{
	cancelLandingIntro();
	closeBriefing();
	g_textToSpeechPlayer.stop();
	g_backgroundMusicPath.clear();
	applyBackgroundMusicState();
	g_combat.clear();
	g_pauseMenu.close();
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
	loadWorldTexts(g_gameInfo->directory);
	const auto pictureFrom = [](const std::filesystem::path& file) {
		return file.empty() ? nullptr : loadTextureFromFile(file.string(), 0, 0);
	};
	g_title.open(*g_gameInfo, pictureFrom(g_gameInfo->background), label, pictureFrom(g_gameInfo->logo));
	g_title.failed(problem);
}

static bool startNewGame(Difficulty difficulty)
{
	g_combat.difficulty = difficulty;
	g_campaign = {};
	g_currentProjectPath.clear();
	g_playerLife.gameOver = false;
	g_playerLife.livesRemaining = PlayerLife::initialLives;
	g_autoCheckpoint = {};
	return LoadProjectIntoEngine(g_gameInfo->firstWorld.string());
}

static void answerTitle(TitleScreen::Action action)
{
	switch (action) {
	case TitleScreen::Action::None:
		break;
	case TitleScreen::Action::Continue:
		if (const auto problem = loadSavedGame(); problem.empty()) {
			g_title.close();
		}
		else {
			g_title.failed(problem);
		}
		break;
	case TitleScreen::Action::NewGame:
		showCampaignMap(missionsBefore(*g_gameInfo, g_gameInfo->firstWorld), [] {
			if (startNewGame(g_title.difficulty())) {
				g_title.close();
			}
		});
		break;
	case TitleScreen::Action::Language:
		chooseLanguage(language() == Language::Italian ? Language::English : Language::Italian);
		break;
	case TitleScreen::Action::Fullscreen:
		ToggleFullscreen(g_hWnd);
		break;
	case TitleScreen::Action::Music:
		g_backgroundMusicEnabled = !g_backgroundMusicEnabled;
		break;
	case TitleScreen::Action::Effects:
		g_soundEffectsEnabled = !g_soundEffectsEnabled;
		break;
	case TitleScreen::Action::Quit:
		DestroyWindow(g_hWnd);
		return;
	}
	// Loading time is not play time, and the key that chose is not for the game.
	g_resetSimulationClock = true;
	g_savePointEnterWasPressed = g_savePointEscapeWasPressed = true;
}

static void pressTitleKey(WPARAM key, bool repeated)
{
	switch (key) {
	case VK_UP:
	case 'W':
		g_title.press(TitleScreen::Key::Up);
		break;
	case VK_DOWN:
	case 'S':
		g_title.press(TitleScreen::Key::Down);
		break;
	case VK_ESCAPE:
		g_title.press(TitleScreen::Key::Escape);
		break;
	case VK_RETURN:
		if (!repeated) {
			answerTitle(g_title.press(TitleScreen::Key::Enter));
		}
		break;
	case VK_F5:
		if (!repeated) {
			ToggleFullscreen(g_hWnd);
		}
		break;
	default:
		break;
	}
}

static void pressPause(PauseMenu::Key key)
{
	switch (g_pauseMenu.press(key)) {
	case PauseMenu::Action::None:
		break;
	case PauseMenu::Action::Save:
		saveGame();
		break;
	case PauseMenu::Action::Load:
		if (const auto problem = loadSavedGame(); !problem.empty()) {
			g_pauseMenu.failed(problem);
		}
		break;
	case PauseMenu::Action::Title:
		openTitle();
		break;
	}
	// The recovery panel polls these keys: this press was not for it.
	g_savePointEnterWasPressed = g_savePointEscapeWasPressed = true;
	g_resetSimulationClock = true;
}

static void pressPauseKey(WPARAM key)
{
	switch (key) {
	case 'P': pressPause(PauseMenu::Key::Pause); break;
	case 'S': pressPause(PauseMenu::Key::Save); break;
	case 'L': pressPause(PauseMenu::Key::Load); break;
	case 'Q': pressPause(PauseMenu::Key::Title); break;
	case VK_RETURN: pressPause(PauseMenu::Key::Enter); break;
	case VK_ESCAPE:
		g_escapeConsumedByOverlay = true;
		pressPause(PauseMenu::Key::Escape);
		break;
	default: break;
	}
}

static
void RestartGameFromBeginning()
{
	if (g_currentProjectPath.empty()) {
		return;
	}

	const auto& first = g_mission.plan().firstWorld;
	const auto projectPath = first.empty() ? g_currentProjectPath : g_currentWorldDir + first;
	g_campaign = {};
	g_currentProjectPath.clear();
	g_playerLife.gameOver = false;
	g_playerLife.livesRemaining = PlayerLife::initialLives;
	g_autoCheckpoint = {};
	LoadProjectIntoEngine(projectPath);
}

static
void ContinueStory()
{
	const auto next = g_currentWorldDir + g_mission.plan().nextWorld;
	g_campaign = { g_missionSummary.totalScore(), g_missionSummary.totalSeconds(), g_arsenal.state(),
		g_playerKit.flashlight, g_playerKit.flashlightOn, g_playerKit.flashlightCharge };
	LoadProjectIntoEngine(next);
}

static
bool OpenProjectFromMenu(HWND hWnd)
{
	char fileName[MAX_PATH] = { 0 };
	OPENFILENAME openFile = { 0 };
	openFile.lStructSize = sizeof(openFile);
	openFile.hwndOwner = hWnd;
	openFile.hInstance = g_hInstance;
	openFile.lpstrFilter =
		"nuRCADE project/world (*.nurcadeproj.json;*.world.json;*.json)\0*.nurcadeproj.json;*.world.json;*.json\0"
		"All files (*.*)\0*.*\0";
	openFile.lpstrFile = fileName;
	openFile.nMaxFile = MAX_PATH;
	openFile.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
	const auto title = translated("Open nuRCADE Project or World");
	openFile.lpstrTitle = title.c_str();

	if (!GetOpenFileName(&openFile)) {
		return false;
	}

	g_campaign = {};
	return LoadProjectOrWorldIntoEngine(fileName);
}

static
void ToggleBackgroundMusic()
{
	g_backgroundMusicEnabled = !g_backgroundMusicEnabled;
	applyBackgroundMusicState();
}

static
void ToggleSoundEffects()
{
	g_soundEffectsEnabled = !g_soundEffectsEnabled;
	if (!g_soundEffectsEnabled && g_landingIntro) {
		g_landingIntro->silence();
	}
	updateBackgroundMusicMenu();
}

static
void ToggleEventSpeech()
{
	g_eventSpeechEnabled = !g_eventSpeechEnabled;
	if (!g_eventSpeechEnabled) {
		g_textToSpeechPlayer.stop();
	}
	updateBackgroundMusicMenu();
}

static
void TogglePlayerImmortal()
{
	if (!g_developerMode) {
		return;
	}

	g_playerLife.immortal = !g_playerLife.immortal;
	updateBackgroundMusicMenu();
}

static
void GivePlayerAllKeys()
{
	if (g_developerMode) {
		pushEventMessage(giveAllKeys(g_playerKit));
		syncWorldDoorKeyring();
	}
}

static
void GivePlayerAllWeapons()
{
	if (g_developerMode) {
		pushEventMessage(giveAllWeapons(g_arsenal));
	}
}

static
void RefillPlayerAmmo()
{
	if (g_developerMode) {
		pushEventMessage(refillAmmo(g_arsenal));
	}
}

static
void RefillPlayerEnergy()
{
	if (g_developerMode) {
		pushEventMessage(refillEnergy(g_playerLife));
	}
}

static
void JumpToDeveloperLayer(size_t menuIndex)
{
	if (!g_developerMode
		|| menuIndex >= g_developerLayerMenuIds.size()
		|| g_currentProjectPath.empty()) {
		return;
	}

	const auto targetLayerId = g_developerLayerMenuIds[menuIndex];
	if (targetLayerId.empty()) {
		return;
	}

	const auto previousLayerId = g_activeLayerId;
	g_activeLayerId = targetLayerId;
	if (!SwitchToActiveLayer(nullptr, true)) {
		g_activeLayerId = previousLayerId;
		return;
	}

	g_lifts.reset();
	g_savePoints.cancel();
	if (g_developerLayerMenu != nullptr) {
		CheckMenuRadioItem(
			g_developerLayerMenu,
			ID_DEV_LEVEL_FIRST,
			ID_DEV_LEVEL_LAST,
			ID_DEV_LEVEL_FIRST + static_cast<UINT>(menuIndex),
			MF_BYCOMMAND);
	}
	pushEventMessage("Arrived at " + g_lifts.displayName(targetLayerId));
}

static
void SetBackgroundMusicVolume(int volumePercent)
{
	g_backgroundMusicVolumePercent = clampPercent(volumePercent);
	applyBackgroundMusicState();
}

static
void AdjustBackgroundMusicVolume(int deltaPercent)
{
	SetBackgroundMusicVolume(g_backgroundMusicVolumePercent + deltaPercent);
}

static
void ResetBackgroundMusicVolume()
{
	SetBackgroundMusicVolume(g_backgroundMusicInitialVolumePercent);
}

static
void SetProjectionWindowScale(double scale, bool fitToScreen)
{
	g_projectionWindowFitToScreen = fitToScreen;
	g_projectionWindowScale = fitToScreen
		? projectionWindowFitScaleToScreen()
		: clampProjectionWindowScale(scale);
	resizeWindowForProjectionScale(g_projectionWindowScale);
	updateBackgroundMusicMenu();
}


/* -------------------------------------------------------------------------- */

int APIENTRY WinMain(HINSTANCE hInstance,
	HINSTANCE hPrevInstance,
	LPSTR     lpCmdLine,
	int       nCmdShow)
{
	MSG msg = { 0 };
	auto options = parseCommandLineOptions(lpCmdLine);
	try {
		const auto file = options.projectPath.empty() ? bundledGameFile() : std::filesystem::path(options.projectPath);
		if (isGameFile(file)) {
			g_gameInfo = readGameInfo(file);
			options.projectPath = g_gameInfo->firstWorld.string();
			g_capture.setName(g_gameInfo->saves);
			useFonts(*g_gameInfo);
			loadWorldTexts(g_gameInfo->directory);
		}
	}
	catch (const std::exception& error) {
		showMessage(nullptr, error.what(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return 1;
	}
	g_combat.difficulty = options.difficulty.value_or(Difficulty::Commander);
	if (!options.rendererError.empty()) {
		showMessage(nullptr, options.rendererError.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return 1;
	}
	g_developerMode = options.developerMode;
	setLanguage(startLanguage(options.language));

	if (InitInstance(hInstance, nCmdShow, !options.startWindowed) != S_OK) {
		return FALSE;
	}

	g_hInstance = hInstance;

	if (options.renderer == RendererBackend::OpenGL) {
		reportLoading(0.03, "Starting the graphics");
		try {
			g_openGLRenderer = makeOpenGLRenderer();
			updateRendererMenuAndTitle();
		}
		catch (const std::exception& error) {
			g_loadingScreen.reset();
			showMessage(g_hWnd, error.what(), "nuRCADE OpenGL startup failed", MB_OK | MB_ICONERROR);
			DestroyWindow(g_hWnd);
			return 1;
		}
	}

	restoreProgramVolume(settingsDirectory());
	if (g_guideSpeechEnabled) {
		g_textToSpeechPlayer.prepare();
	}
	g_backgroundMusicEnabled = options.backgroundMusicEnabled;
	g_soundEffectsEnabled = options.soundEffectsEnabled;
	g_playerLife.immortal = g_developerMode && options.playerImmortal;
	rebuildMenus();

	const auto resumed = options.resume && loadSavedGame().empty();
	const bool titleFirst = g_gameInfo && !resumed && !options.difficulty;
	if (titleFirst) {
		g_loadingScreen.reset();
		openTitle();
	}
	const auto loaded = resumed || titleFirst || (options.projectPath.empty()
		? LoadDefaultWorldIntoEngine()
		: LoadProjectOrWorldIntoEngine(options.projectPath));
	g_loadingScreen.reset();
	if (!loaded) {
		return 1;
	}
	if (g_fullscreen) {
		g_fullscreenHelpUntil = GetTickCount64() + kFullscreenHelpMs;
	}
	SetTimer(g_hWnd, kCursorIdleTimer, kCursorIdleMs, nullptr);
	if (options.testTextToSpeech) {
		pushEventMessage("Neural speech test", SpeechSource::Test);
	}



	g_bActive = TRUE;

	using Clock = std::chrono::steady_clock;
	using Ms = std::chrono::duration<double, std::milli>;
	SimulationClock simulation;
	auto lastFrameTick = Clock::now();
	for (;;) {
		if (!g_bActive) {
			const auto gotMessage = GetMessage(&msg, NULL, 0U, 0U);
			if (gotMessage <= 0) {
				break;
			}

			TranslateMessage(&msg);
			DispatchMessage(&msg);
			simulation.reset();
			lastFrameTick = Clock::now();
			continue;
		}

		while (PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE)) {
			if (msg.message == WM_QUIT) {
				return int(msg.wParam);
			}

			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}

		if (g_bActive && (g_campaignMap.isOpen() || g_title.isOpen())) {
			if (g_campaignMap.isOpen()) {
				const auto seconds = std::chrono::duration<double>(Clock::now() - lastFrameTick).count();
				if (g_campaignMap.advance((std::min)(seconds, 0.1)) == CampaignMap::Event::Shot) {
					playWeaponSound(g_gameInfo->mapShot.string());
				}
				lastFrameTick = Clock::now();
				paintWindow([](HudCanvas& canvas, const HudRect& area) { g_campaignMap.draw(canvas, area); });
				Sleep(5);
				simulation.reset();
				continue;
			}
			paintWindow([](HudCanvas& canvas, const HudRect& area) {
				g_title.draw(canvas, area, { g_fullscreen, g_backgroundMusicEnabled, g_soundEffectsEnabled });
			});
			Sleep(15);
			simulation.reset();
			lastFrameTick = Clock::now();
			continue;
		}

		if (g_bActive) {
			const auto frameTick = Clock::now();
			const auto resetSimulation = std::exchange(g_resetSimulationClock, false);
			if (resetSimulation) {
				simulation.reset();
			}
			const double interFrameMs = resetSimulation ? 0.0 : Ms(frameTick - lastFrameTick).count();
			lastFrameTick = frameTick;
			// Skip the very first (huge) interval so the average settles cleanly.
			if (interFrameMs > 0.0 && interFrameMs < 1000.0) {
				emaUpdate(g_frameStats.frameMs, interFrameMs);
				g_frameStats.fps = g_frameStats.frameMs > 0.0
					? 1000.0 / g_frameStats.frameMs
					: 0.0;
			}

			const auto updateBegin = Clock::now();
			const auto steps = simulation.advance(interFrameMs / 1000.0);
			for (int step = 0; step < steps && !g_resetSimulationClock && !g_pauseMenu.isOpen(); ++step) {
				g_virtualClock.advance(SimulationClock::stepSeconds);
				if (g_landingIntro) {
					updateLandingIntro(SimulationClock::stepSeconds);
					continue;
				}
				if (g_briefingOpen) {
					continue;
				}
				MovePlayer(SimulationClock::stepSeconds);
				UpdateActors(SimulationClock::stepSeconds);
			}
			g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
			emaUpdate(g_frameStats.updateMs, Ms(Clock::now() - updateBegin).count());

			try {
				Render3DEnvironment();
			}
			catch (const std::exception& error) {
				showMessage(g_hWnd, error.what(), "nuRCADE renderer failed", MB_OK | MB_ICONERROR);
				DestroyWindow(g_hWnd);
				return 1;
			}
		}
	}

	return int(msg.wParam);
}


/* -------------------------------------------------------------------------- */

static
ATOM WRCstRegisterClass(HINSTANCE hInstance)
{
	WNDCLASSEX wcex;

	wcex.cbSize = sizeof(WNDCLASSEX);

	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = (WNDPROC)WndProc;
	wcex.cbClsExtra = 0;
	wcex.cbWndExtra = 0;
	wcex.hInstance = hInstance;
	wcex.hIcon = LoadIcon(hInstance, (LPCTSTR)IDI_NURCADE);
	wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	wcex.lpszMenuName = (LPCSTR)IDC_NURCADE;
	wcex.lpszClassName = g_szAppWinClass;
	wcex.hIconSm = LoadIcon(wcex.hInstance, (LPCTSTR)IDI_SMALL);

	return RegisterClassEx(&wcex);
}


/* -------------------------------------------------------------------------- */

static
bool SwitchToActiveLayer(
	const SceneLoader::PlayerStart* targetPlayerStart,
	bool preservePlayerStats)
{
	if (g_currentProjectPath.empty()
		|| g_currentWorldPath.empty()
		|| g_activeLayerId.empty()) {
		return false;
	}

	SceneLoader sceneLoader;
	const auto sceneResult =
		sceneLoader.loadFromDocument(g_projectAssets.project, g_activeLayerId);
	if (!sceneResult.success) {
		std::string message = "Failed to switch to layer '"
			+ g_activeLayerId + "'.";
		for (const auto& error : sceneResult.errors) {
			message += "\n";
			message += error;
		}

		showMessage(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	const auto previousStats = g_playerLife.stats;
	g_combat.syncActorStates(g_sceneSprites);
	g_combat.syncPropStates();
	const auto previousWeapons = g_arsenal.state();

	auto previousWorldMap = std::move(theWorldMap);
	auto previousPlayer = std::move(g_player);

	if (!SetupWorld(g_projectAssets,
		g_currentWorldPath,
		g_currentWorldDir,
		&sceneResult.scene,
		g_currentProjectDir,
		g_activeLayerId,
		targetPlayerStart,
		preservePlayerStats)) {
		theWorldMap = std::move(previousWorldMap);
		g_player = std::move(previousPlayer);
		g_playerLife.stats = previousStats;
		return false;
	}

	cancelLandingIntro();
	closeBriefing();
	if (preservePlayerStats) {
		g_playerLife.stats = previousStats;
		g_arsenal.restore(previousWeapons);
	}

	return true;
}


/* -------------------------------------------------------------------------- */

static void selectElevatorFloor(size_t floor)
{
	const auto refusal = g_lifts.selectFloor(floor, g_activeLayerId, g_playerKit);
	if (!refusal.empty()) {
		pushEventMessage(refusal);
	}
	if (const auto& ride = g_lifts.ride()) {
		playDoorOpeningEffectAt(ride->row, ride->column);
	}
}

static bool handleElevatorSelectionKey(WPARAM key, bool repeated)
{
	if (!g_lifts.panel().visible) {
		return false;
	}

	const auto number = key >= '1' && key <= '9' ? key - '1'
		: key >= VK_NUMPAD1 && key <= VK_NUMPAD9 ? key - VK_NUMPAD1 : g_lifts.layerOrder().size();
	if (number < g_lifts.layerOrder().size()) {
		if (!repeated) {
			selectElevatorFloor(number);
		}
		return true;
	}

	switch (key) {
	case VK_ESCAPE:
		g_lifts.cancelSelection();
		pushEventMessage("Destination selection cancelled");
		return true;
	case VK_UP:
	case 'W':
		if (!repeated) {
			g_lifts.moveSelection(-1);
		}
		return true;
	case VK_DOWN:
	case 'S':
		if (!repeated) {
			g_lifts.moveSelection(1);
		}
		return true;
	case VK_RETURN:
		if (!repeated) {
			selectElevatorFloor(g_lifts.panel().selectedIndex);
		}
		return true;
	default:
		return false;
	}
}

/* -------------------------------------------------------------------------- */

static
void UpdateLayerTransition(double deltaSeconds)
{
	if (!g_player || !theWorldMap) {
		return;
	}

	// Give the guide and the companion time to clear the threshold even on immediate floor selection.
	const auto update = g_lifts.update(g_activeLayerId, *g_player, *theWorldMap, deltaSeconds,
		g_guide.boarding(g_sceneSprites) || g_companion.boarding());
	if (update.panelOpened) {
		pushEventMessage("Choose destination");
	}
	if (!update.arrival) {
		return;
	}

	const auto& arrival = *update.arrival;
	const auto* start = arrival.hasTargetPlayerStart ? &arrival.targetPlayerStart : nullptr;
	const auto cabinSide = g_guide.cabinSide();
	g_activeLayerId = arrival.toLayer;
	if (!SwitchToActiveLayer(start, true)) {
		return;
	}
	g_lifts.arrive(arrival, *theWorldMap);
	if (arrival.oneWay) {
		g_autoCheckpoint = GameCheckpoint::takeAfterPassage(g_activeLayerId, currentProgress());
		pushEventMessage(g_lifts.displayName(g_activeLayerId));
		return;
	}
	if (start != nullptr) {
		g_guide.setCabinSide(cabinSide);
		playDoorOpeningEffectAt(
			static_cast<int>(std::floor(start->yCell)),
			static_cast<int>(std::floor(start->xCell)));
	}
}


/* -------------------------------------------------------------------------- */

// A lift or checkpoint can replace the level, so do not keep the result.
static
ActorScene currentActorScene()
{
	return { *g_player, *theWorldMap, g_sceneSprites };
}

static void guideSays(const std::string& message)
{
	pushEventMessage(message, SpeechSource::Guide);
	if (g_guideSpeechEnabled) g_actorSounds.speechSecondsRemaining = 5.0;
}

static void companionSays(const std::string& message)
{
	pushEventMessage(message, SpeechSource::Captive);
	if (g_guideSpeechEnabled) g_actorSounds.speechSecondsRemaining = 5.0;
}

static
void UpdateActors(double deltaSeconds)
{
	g_instruments[InstrumentReadings::Time] += deltaSeconds;
	if (!g_player || !theWorldMap) {
		return;
	}

	auto actorPositions = g_combat.actorPositions(g_sceneSprites);
	if (const auto guide = g_guide.position(g_sceneSprites)) {
		actorPositions.push_back(*guide);
	}
	if (const auto companion = g_companion.position(g_sceneSprites)) {
		actorPositions.push_back(*companion);
	}
	std::vector<WorldMap::DoorEvent> doorEvents;
	theWorldMap->advanceDynamicTextures(deltaSeconds);
	theWorldMap->updateDoors(
		g_player->getX(),
		g_player->getY(),
		actorPositions,
		deltaSeconds,
		&doorEvents);
	playDoorOpeningEffects(doorEvents);

	updatePlayerPropViewLift();
	UpdateLayerTransition(deltaSeconds);
	reportSilentOutput();
	updateSavePointInteraction();
	g_sceneSprites.setPlayerBody(g_player->getPosition(),
		maxDouble(4.0, (std::min)(theWorldMap->getCellDx(), theWorldMap->getCellDy()) / 8.0));
	updatePlayerPickups();
	if (g_playerLife.alive() && !g_gameCompleted) {
		g_guide.update(guideScene(), deltaSeconds);
		g_companion.update(guideScene(), g_combat.ledger, deltaSeconds);
	}
	g_guide.updateProjection(guideScene(), deltaSeconds);
	updatePlayerLifeState(deltaSeconds);
	g_playerLife.updateDamageFlash(deltaSeconds);
	if (g_playerLife.alive()
		&& !g_gameCompleted
		&& !g_playerLife.gameOver) {
		g_missionElapsedSeconds += deltaSeconds;
	}

	if (g_playerLife.alive() && !g_gameCompleted) {
		const bool flashlight = g_openGLRenderer && g_playerKit.flashlightOn; // The classic renderer does not show it.
		if (flashlight && g_playerKit.drainFlashlight(deltaSeconds, theWorldMap->flashlightBatterySeconds())) {
			playWorldSoundEffect(kFlashlightSound);
			pushEventMessage(kFlashlightEmptyMessage);
		}
		g_combat.update(currentActorScene(), deltaSeconds, flashlight);
	}
	g_combat.advanceAnimations(g_sceneSprites, deltaSeconds);
	if (g_arsenal.advance(deltaSeconds, g_playerMovingThisFrame)) {
		announceWeaponReload();
	}
	updateGameCompletionState();
	if (g_gameCompleted && g_missionSummary.advance(deltaSeconds)) {
		playWorldSoundEffect(Combat::rangedAttackSound, 38);
	}
}


/* -------------------------------------------------------------------------- */

static
void MovePlayer(double deltaSeconds)
{
	g_playerMovingThisFrame = false;

	if (!g_player || !theWorldMap || !g_playerLife.alive() || g_gameCompleted) {
		return;
	}

	if (g_lifts.ride() || g_lifts.panel().visible) {
		return;
	}

	if (g_savePoints.panel().visible) {
		updateSavePointPanelInput();
		return;
	}
	const auto previousPosition = g_player->getPosition();

	// Progressive-turn state, retained across simulation steps.
	static int turnDir = 0;                 // -1 left, +1 right, 0 idle
	static double turnRateDegPerSec = 0.0;  // current ramped rate
	static double turnAccumUnits = 0.0;     // fractional angle-unit carryover

	const bool shift_pressed = pollKey(VK_LSHIFT) || pollKey(VK_RSHIFT) || pollKey(VK_SHIFT);
	int speedFact = SPEED_FACTOR;
	const auto* heldWeapon = g_arsenal.active();
	const double aimZoom = heldWeapon ? heldWeapon->zoom() : 1.0;

	if (shift_pressed) {
		speedFact = RUNNING_SPEED_FACTOR;
		// Strafing takes over Left/Right; reset the turn ramp so it starts fresh on release.
		turnDir = 0;
		turnRateDegPerSec = 0.0;
		turnAccumUnits = 0.0;
		if (pollKey(VK_LEFT)) {
			g_current_cell_of_player =
				movePlayerRespectingDestructibleProps(
					KEYBSTEP,
					-g_player->deg90());
			g_playerMovingThisFrame = true;
		}
		else if (pollKey(VK_RIGHT)) {
			g_current_cell_of_player =
				movePlayerRespectingDestructibleProps(
					-KEYBSTEP,
					-g_player->deg90());
			g_playerMovingThisFrame = true;
		}
	}
	else {
		int requestedTurnDir = 0;
		if (pollKey(VK_LEFT)) {
			requestedTurnDir = -1;
		}
		else if (pollKey(VK_RIGHT)) {
			requestedTurnDir = 1;
		}

		// Turn feel, overridable per-world (falls back to the built-in defaults).
		double turnBaseDegPerSec = kTurnBaseDegPerSec;
		double turnMaxDegPerSec = kTurnMaxDegPerSec;
		double turnAccelDegPerSec2 = kTurnAccelDegPerSec2;
		if (theWorldMap) {
			turnBaseDegPerSec = theWorldMap->getPlayerTurnBaseDegPerSec();
			turnMaxDegPerSec = theWorldMap->getPlayerTurnMaxDegPerSec();
			turnAccelDegPerSec2 = theWorldMap->getPlayerTurnAccelDegPerSecSq();
		}

		// Through a telescopic sight the same movement looks larger.
		turnBaseDegPerSec /= aimZoom;
		turnMaxDegPerSec /= aimZoom;
		turnAccelDegPerSec2 /= aimZoom;

		if (requestedTurnDir != 0) {
			if (requestedTurnDir != turnDir) {
				// New press or reversed direction: start from the base rate.
				turnRateDegPerSec = turnBaseDegPerSec;
				turnAccumUnits = 0.0;
			}
			else {
				turnRateDegPerSec += turnAccelDegPerSec2 * deltaSeconds;
				if (turnRateDegPerSec > turnMaxDegPerSec) {
					turnRateDegPerSec = turnMaxDegPerSec;
				}
			}
			turnDir = requestedTurnDir;

			const double unitsPerDegree =
				static_cast<double>(g_player->deg360()) / 360.0;
			turnAccumUnits += turnRateDegPerSec * deltaSeconds * unitsPerDegree;

			const int stepUnits = static_cast<int>(turnAccumUnits);
			if (stepUnits > 0) {
				turnAccumUnits -= stepUnits;
				g_player->rotate(static_cast<double>(turnDir * stepUnits));
			}
		}
		else {
			turnDir = 0;
			turnRateDegPerSec = 0.0;
			turnAccumUnits = 0.0;
		}
	}

	bool move_up_down = false;

	if (pollKey(VK_UP)) {
		g_current_cell_of_player =
			movePlayerRespectingDestructibleProps(KEYBSTEP * speedFact);

		move_up_down = true;
		g_playerMovingThisFrame = true;
	}
	else if (pollKey(VK_DOWN)) {
		g_current_cell_of_player =
			movePlayerRespectingDestructibleProps(-KEYBSTEP * speedFact);

		move_up_down = true;
		g_playerMovingThisFrame = true;
	}
	updateFootsteps(previousPosition, shift_pressed && move_up_down);

	if (g_openGLRenderer) {
		ViewTilt::setReach(*g_player, *theWorldMap, g_fullscreen ? ViewTilt::kTurnedDegrees : ViewTilt::kShiftedDegrees);
	}
	else {
		g_player->setSlopeLimit(g_player->classicSlopeLimit());
	}
	static ViewTilt tilt;
	tilt.advance(*g_player, *theWorldMap, pollKey(VK_PRIOR) ? 1 : pollKey(VK_NEXT) ? -1 : 0, deltaSeconds, aimZoom);

	if (pollKey(VK_END)) {
		g_player->setCenterProj(double(0.90));
	}
	else if (pollKey(VK_HOME)) {
		g_player->setCenterProj(double(0.10));
	}

	Arsenal::Controls controls{ .fire = pollKey(VK_SPACE), .reload = pollKey('R'), .aim = pollKey('Z') };
	for (size_t index = 0; index < controls.select.size(); ++index) {
		controls.select[index] = pollKey('1' + static_cast<int>(index));
	}
	controls.unarmed = pollKey('0');
	const auto action = g_arsenal.operate(controls);
	if (action.fired) {
		const auto& weapon = *g_arsenal.active();
		if (action.fireSound) {
			playWeaponSound(weapon.fireSoundPath());
		}
		g_combat.alertActors(currentActorScene(), weapon);
		if (g_combat.firePlayerWeapon(currentActorScene(), weapon)) {
			playWeaponSound(weapon.hitSoundPath());
		}
	}
	if (action.reloaded) {
		announceWeaponReload();
	}
}


/* -------------------------------------------------------------------------- */

static const FrameBuffer& renderSoftwareFrame(const RenderSceneView& scene, int width, int height)
{
	if (!g_softwareRenderer) {
		g_softwareRenderer = std::make_unique<RaycastEngine>(SCALE);
		g_softwareRenderer->setBrightness(g_sceneLighting.brightness);
		g_softwareRenderer->setDepthShadingLevel(g_sceneLighting.depthShading);
	}
	g_softwareRenderer->renderToFrameBuffer(scene, width, height);
	return g_softwareRenderer->frameBuffer();
}

static const FrameBuffer& renderActiveFrame(const RenderSceneView& scene, int width, int height,
	OpenGLProjection projection)
{
	const auto requested = std::exchange(g_requestedRenderer, std::nullopt);
	if (requested && *requested != activeRendererBackend()) {
		try {
			if (*requested == RendererBackend::Software && g_worldFormatVersion == 3) {
				throw std::runtime_error("Version 3 worlds require OpenGL.");
			}
			// Validate the first frame before changing the active renderer or its menu selection.
			if (*requested == RendererBackend::OpenGL) {
				auto candidate = makeOpenGLRenderer();
				const auto& frame = candidate->render(scene, width, height, g_sceneLighting, projection);
				g_openGLRenderer = std::move(candidate);
				updateRendererMenuAndTitle();
				return frame;
			}
			const auto& frame = renderSoftwareFrame(scene, width, height);
			g_openGLRenderer.reset();
			updateRendererMenuAndTitle();
			return frame;
		}
		catch (const std::exception& error) {
			showMessage(g_hWnd, error.what(), "nuRCADE renderer switch failed", MB_OK | MB_ICONERROR);
		}
	}

	return g_openGLRenderer
		? g_openGLRenderer->render(scene, width, height, g_sceneLighting, projection)
		: renderSoftwareFrame(scene, width, height);
}

static
void Render3DEnvironment() {
	RECT rt{};
	GetClientRect(g_hWnd, &rt);

	const auto clientWidth = static_cast<int>(rt.right - rt.left);
	const auto clientHeight = static_cast<int>(rt.bottom - rt.top);
	const auto desiredRenderWidth = static_cast<int>(
		std::round(RENDER_X_RES * g_projectionWindowScale));
	const auto desiredRenderHeight = static_cast<int>(
		std::round(RENDER_Y_RES * g_projectionWindowScale));
	// Bottom teletype panel height is configured per-world (0 when the log is disabled).
	const bool panoramic = g_fullscreen && g_openGLRenderer;
	int bottomPanelHeight = 0;
	if (!panoramic && theWorldMap && theWorldMap->messageLog().enabled) {
		const auto lines = clampInt(theWorldMap->messageLog().maxLines, 1, 4);
		bottomPanelHeight = lines * EVENT_LOG_LINE_HEIGHT + 16;
	}
	const auto availableRenderWidth =
		(std::max)(1, clientWidth - (panoramic ? 0 : HUD_PANEL_X_RES));
	const auto availableRenderHeight =
		(std::max)(1, clientHeight - bottomPanelHeight);
	auto renderWidth = g_fullscreen ? availableRenderWidth : (std::min)(availableRenderWidth, desiredRenderWidth);
	auto renderHeight = g_fullscreen ? availableRenderHeight : (std::min)(availableRenderHeight, desiredRenderHeight);
	if (!panoramic) {
		if (renderWidth * RENDER_Y_RES > renderHeight * RENDER_X_RES) {
			renderWidth = (std::max)(1, renderHeight * RENDER_X_RES / RENDER_Y_RES);
		}
		else {
			renderHeight = (std::max)(1, renderWidth * RENDER_Y_RES / RENDER_X_RES);
		}
	}
	const auto clientVideoPosX = 0;
	const auto clientVideoPosY = 0;

	if (g_player && theWorldMap && renderWidth > 0 && renderHeight > 0) {
		// Reserve a 1px ring at the edge of the viewport for the static grey border so
		// the per-frame projection blit never overwrites it (which caused flicker).
		// presentFrameBuffer blits with a negative DestHeight (vertical mirror for the
		// bottom-up DIB); that bottom destination edge is inclusive, so the blit reaches
		// one extra device row at the bottom. Reserve 2px there, 1px on the other sides.
		const bool inset = !panoramic && renderWidth > 3 && renderHeight > 3;
		const int insetLeft = inset ? 1 : 0;
		const int insetTop = inset ? 1 : 0;
		const int insetRight = inset ? 1 : 0;
		const int insetBottom = inset ? 2 : 0;
		const int innerWidth = renderWidth - insetLeft - insetRight;
		const int innerHeight = renderHeight - insetTop - insetBottom;

		using Clock = std::chrono::steady_clock;
		using Ms = std::chrono::duration<double, std::milli>;

		const auto poses = g_landingIntro ? g_landingIntro->pose(*theWorldMap) : std::span<const ModelPose>{};
		if (g_landingIntro) {
			g_landingIntro->carry(g_sceneSprites, *theWorldMap);
			g_landingIntro->measure(g_instruments);
		}
		else {
			g_lifts.measure(g_activeLayerId, g_instruments);
		}
		const RenderSceneView scene{
			g_landingIntro ? g_landingIntro->camera() : *g_player,
			*theWorldMap,
			g_sceneSprites.all(),
			g_landingIntro ? nullptr : g_arsenal.active(),
			poses,
			g_landingIntro ? nullptr : g_guide.hologram(),
			g_landingIntro ? 0.0 : g_playerKit.flashlightStrength(),
			g_landingIntro ? &g_landingIntro->effects() : &g_combat.plasma,
			&g_instruments,
			g_landingIntro ? g_landingIntro->roll() : 0.0
		};
		const auto renderBegin = Clock::now();
		// The HUD stays at client resolution.
		const auto scale = panoramic && g_sceneQuality == SceneQuality::Fast
			? (std::min)({ 1.0, 2560.0 / innerWidth, 1080.0 / innerHeight }) : 1.0;
		const auto internalWidth = (std::max)(1, static_cast<int>(std::lround(innerWidth * scale)));
		const auto internalHeight = (std::max)(1, static_cast<int>(std::lround(innerHeight * scale)));
		const auto projection = panoramic ? OpenGLProjection::Panoramic : OpenGLProjection::Legacy;
		const auto* frame = &renderActiveFrame(scene, internalWidth, internalHeight, projection);
		const auto srcWidth = g_openGLRenderer ? static_cast<int>(frame->width()) : g_player->getXProjRes();
		const auto srcHeight = g_openGLRenderer ? static_cast<int>(frame->height()) : g_player->getYProjRes();
		const auto renderMs = g_openGLRenderer
			? Ms(Clock::now() - renderBegin).count()
			: g_softwareRenderer->lastRenderProfile().totalMs;
		emaUpdate(g_frameStats.renderMs, renderMs);

		g_capture.submit(*frame, srcWidth, srcHeight);
		if (g_presenter.ready() && g_presenter.beginFrame()) {
			// Hardware path: GPU-scaled 3D frame + GDI HUD via Direct2D interop.
			const auto presentBegin = Clock::now();
			const RECT viewportRect{
				clientVideoPosX + insetLeft,
				clientVideoPosY + insetTop,
				clientVideoPosX + insetLeft + innerWidth,
				clientVideoPosY + insetTop + innerHeight
			};
			g_presenter.draw3D(
				*frame, viewportRect, srcWidth, srcHeight);
			emaUpdate(g_frameStats.presentMs, Ms(Clock::now() - presentBegin).count());

			const auto hudBegin = Clock::now();
			if (HDC hdc = g_presenter.beginGdi()) {
				drawDamageFlashOverlay(
					hdc, clientVideoPosX + insetLeft, clientVideoPosY + insetTop,
					innerWidth, innerHeight);
				drawPlayerDeathOverlay(
					hdc, clientVideoPosX + insetLeft, clientVideoPosY + insetTop,
					innerWidth, innerHeight);
				drawRuntimeHud(
					hdc, clientVideoPosX, clientVideoPosY,
					clientWidth, clientHeight, renderWidth, renderHeight, panoramic);
				drawPauseMenu(hdc, clientVideoPosX, clientVideoPosY, renderWidth, renderHeight);
				g_capture.overlay(hdc, clientVideoPosX, clientVideoPosY);
				g_presenter.endGdi();
			}
			emaUpdate(g_frameStats.hudMs, Ms(Clock::now() - hudBegin).count());

			g_presenter.endFrame();
		}
		else {
			// Legacy fallback: DirectDraw primary + GDI StretchDIBits / HUD.
			POINT screenClientOrigin{ 0, 0 };
			ClientToScreen(g_hWnd, &screenClientOrigin);
			const auto screenVideoPosX = screenClientOrigin.x;
			const auto screenVideoPosY = screenClientOrigin.y;

			const auto presentBegin = Clock::now();
			presentFrameBuffer(
				screenVideoPosX + insetLeft,
				screenVideoPosY + insetTop,
				innerWidth,
				innerHeight,
				*frame,
				srcWidth,
				srcHeight);
			emaUpdate(g_frameStats.presentMs, Ms(Clock::now() - presentBegin).count());

			const auto hudBegin = Clock::now();
			DdxDevice::Ctx dctx(DdxDevice::getInstance());
			if (HDC hdc = dctx.getDc()) {
				drawDamageFlashOverlay(
					hdc, screenVideoPosX + insetLeft, screenVideoPosY + insetTop,
					innerWidth, innerHeight);
				drawPlayerDeathOverlay(
					hdc, screenVideoPosX + insetLeft, screenVideoPosY + insetTop,
					innerWidth, innerHeight);
				drawRuntimeHud(
					hdc, screenVideoPosX, screenVideoPosY,
					clientWidth, clientHeight, renderWidth, renderHeight, panoramic);
				drawPauseMenu(hdc, screenVideoPosX, screenVideoPosY, renderWidth, renderHeight);
				g_capture.overlay(hdc, screenVideoPosX, screenVideoPosY);
			}
			emaUpdate(g_frameStats.hudMs, Ms(Clock::now() - hudBegin).count());
		}
	}
}


/* -------------------------------------------------------------------------- */

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	int wmId, wmEvent;
	PAINTSTRUCT ps;
	HDC videoHdc, hdc = 0;

	switch (message) {
	case WM_COMMAND:
		wmId = LOWORD(wParam);
		wmEvent = HIWORD(wParam);
		if (g_developerMode
			&& wmId >= ID_DEV_LEVEL_FIRST
			&& wmId <= ID_DEV_LEVEL_LAST) {
			JumpToDeveloperLayer(
				static_cast<size_t>(wmId - ID_DEV_LEVEL_FIRST));
			return 0L;
		}
		// Parse the menu selections:
		switch (wmId)
		{
		case ID_FILE_INFO: {
			char info[256] = { 0 };
			sprintf(
				info,
				"X_RES = %i\r\n"
				"Y_RES = %i\r\n"
				"RENDER_X_RES = %i\r\n"
				"RENDER_Y_RES = %i\r\n"
				"PROJ_X_RES = %i\r\n"
				"PROJ_Y_RES = %i\r\n"
				"PROJECTION_WINDOW_SCALE = %.2f\r\n"
				"VISUAL_DEGREE = %i\r\n"
				"Direct Draw 7 MODE\r\n"
				, X_RES, Y_RES, RENDER_X_RES, RENDER_Y_RES, PROJ_X_RES, PROJ_Y_RES,
				g_projectionWindowScale, VISUAL_DEGREE
			);
			showMessage(hWnd, info, g_szAppTitle, 0);
		}
						 break;

		case ID_FILE_PAUSE:
			g_pauseMenu.isOpen() ? pressPause(PauseMenu::Key::Pause) : pauseGame();
			break;

		case ID_FILE_SAVE_GAME:
			pauseGame();
			pressPause(PauseMenu::Key::Save);
			break;

		case ID_FILE_LOAD_GAME:
			pauseGame();
			pressPause(PauseMenu::Key::Load);
			break;

		case ID_FILE_OPEN_PROJECT:
			OpenProjectFromMenu(hWnd);
			break;

		case ID_AUDIO_BACKGROUND_MUSIC:
			ToggleBackgroundMusic();
			break;

		case ID_AUDIO_SOUND_EFFECTS:
			ToggleSoundEffects();
			break;

		case ID_AUDIO_GUIDE_SPEECH:
			g_guideSpeechEnabled = !g_guideSpeechEnabled;
			if (!g_guideSpeechEnabled) g_textToSpeechPlayer.stop();
			updateBackgroundMusicMenu();
			break;

		case ID_AUDIO_EVENT_SPEECH:
			ToggleEventSpeech();
			break;

		case ID_AUDIO_VOLUME_DOWN:
			AdjustBackgroundMusicVolume(-5);
			break;

		case ID_AUDIO_VOLUME_UP:
			AdjustBackgroundMusicVolume(5);
			break;

		case ID_AUDIO_VOLUME_RESET:
			ResetBackgroundMusicVolume();
			break;

		case ID_VIEW_SCREENSHOT:
			g_capture.photo();
			return 0L;
		case ID_VIEW_RECORD_GIF:
			g_capture.toggle();
			return 0L;
		case ID_VIEW_FULLSCREEN:
			ToggleFullscreen(hWnd);
			return 0L;

		case ID_VIEW_RENDERER_SOFTWARE:
		case ID_VIEW_RENDERER_OPENGL:
			g_requestedRenderer = wmId == ID_VIEW_RENDERER_OPENGL ? RendererBackend::OpenGL : RendererBackend::Software;
			return 0L;

		case ID_VIEW_QUALITY_HIGH:
		case ID_VIEW_QUALITY_FAST:
			g_sceneQuality = wmId == ID_VIEW_QUALITY_HIGH ? SceneQuality::High : SceneQuality::Fast;
			if (g_openGLRenderer) {
				g_openGLRenderer->setAntialiasing(g_sceneQuality == SceneQuality::High ? 4 : 1);
				g_openGLRenderer->setAmbientOcclusion(g_sceneQuality == SceneQuality::High);
			}
			updateRendererMenuAndTitle();
			return 0L;

		case ID_VIEW_PROJECTION_75:
			SetProjectionWindowScale(0.75, false);
			break;

		case ID_VIEW_PROJECTION_90:
			SetProjectionWindowScale(0.90, false);
			break;

		case ID_VIEW_PROJECTION_100:
			SetProjectionWindowScale(1.00, false);
			break;

		case ID_VIEW_PROJECTION_125:
			SetProjectionWindowScale(1.25, false);
			break;

		case ID_VIEW_PROJECTION_150:
			SetProjectionWindowScale(1.50, false);
			break;

		case ID_VIEW_PROJECTION_200:
			SetProjectionWindowScale(2.00, false);
			break;

		case ID_VIEW_PROJECTION_FIT_SCREEN:
			SetProjectionWindowScale(1.00, true);
			break;

		case ID_VIEW_LANGUAGE_ENGLISH:
			chooseLanguage(Language::English);
			break;

		case ID_VIEW_LANGUAGE_ITALIAN:
			chooseLanguage(Language::Italian);
			break;

		case ID_GAME_IMMORTAL:
			TogglePlayerImmortal();
			break;

		case ID_GAME_GIVE_ALL_KEYS:
			GivePlayerAllKeys();
			break;

		case ID_GAME_GIVE_ALL_WEAPONS:
			GivePlayerAllWeapons();
			break;

		case ID_GAME_REFILL_AMMO:
			RefillPlayerAmmo();
			break;

		case ID_GAME_REFILL_ENERGY:
			RefillPlayerEnergy();
			break;

		case IDM_ABOUT:
		case ID_FILE_ABOUT:
			DialogBox(g_hInstance, (LPCTSTR)IDD_ABOUTBOX, hWnd, (DLGPROC)About);
			break;

		case IDM_EXIT:
			SendMessage(hWnd, WM_CLOSE, 0, 0);
			break;

		default:
			return DefWindowProc(hWnd, message, wParam, lParam);
		}
		break;

	case WM_SIZE:
		g_presenter.resize(LOWORD(lParam), HIWORD(lParam));
		break;

	case WM_CLOSE:
		if (g_title.isOpen() || showMessage(
			hWnd,
			"Exit the game?\nUnsaved progress will be lost.",
			"Confirm exit",
			MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
			DestroyWindow(hWnd);
		}
		return 0L;

	case WM_PAINT:
		videoHdc = BeginPaint(hWnd, &ps);
		EndPaint(hWnd, &ps);
		break;

	case WM_ACTIVATE:
		// Pause if minimized.
		g_bActive = !((BOOL)HIWORD(wParam));
		g_cursorHidden = false;
		g_lastMousePosition.reset();
		if (LOWORD(wParam) != WA_INACTIVE) {
			SetTimer(hWnd, kCursorIdleTimer, kCursorIdleMs, nullptr);
		}
		else {
			KillTimer(hWnd, kCursorIdleTimer);
		}
		return 0L;

	case WM_MOUSEMOVE:
		g_title.pointAt({ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) });
		if (g_lastMousePosition != lParam || g_cursorHidden) {
			g_lastMousePosition = lParam;
			g_cursorHidden = false;
			SetCursor(LoadCursor(nullptr, IDC_ARROW));
			SetTimer(hWnd, kCursorIdleTimer, kCursorIdleMs, nullptr);
		}
		return 0L;

	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT && g_cursorHidden && GetForegroundWindow() == hWnd) {
			SetCursor(nullptr);
			return TRUE;
		}
		return DefWindowProc(hWnd, message, wParam, lParam);

	case WM_TIMER:
		if (wParam == kCursorIdleTimer) {
			KillTimer(hWnd, kCursorIdleTimer);
			POINT cursor{};
			RECT client{};
			if (GetForegroundWindow() == hWnd && GetCursorPos(&cursor)
				&& WindowFromPoint(cursor) == hWnd && ScreenToClient(hWnd, &cursor)
				&& GetClientRect(hWnd, &client) && PtInRect(&client, cursor)) {
				g_cursorHidden = true;
				SetCursor(nullptr);
			}
			return 0L;
		}
		break;

	case WM_LBUTTONUP:
		if (g_campaignMap.isOpen()) {
			leaveCampaignMap();
			return 0L;
		}
		if (g_title.isOpen()) {
			answerTitle(g_title.click({ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) }));
			return 0L;
		}
		if (g_lifts.panel().visible && !g_pauseMenu.isOpen()) {
			const POINT cursor{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
			const auto button = std::find_if(g_liftButtons.begin(), g_liftButtons.end(),
				[cursor](const auto& entry) { return entry.first.contains({ cursor.x, cursor.y }); });
			if (button != g_liftButtons.end()) {
				selectElevatorFloor(button->second);
			}
			return 0L;
		}
		break;

	case WM_CHAR:
		if (g_missionSummary.enteringName()) {
			if (wParam == '\r') {
				g_missionSummary.submitName();
			}
			else if (wParam == '\b') {
				g_missionSummary.erase();
			}
			else if (wParam < 128) {
				g_missionSummary.type(static_cast<char>(wParam));
			}
			return 0L;
		}
		break;

	case WM_KEYDOWN:
		if (g_campaignMap.isOpen()) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				if (wParam == VK_RETURN) leaveCampaignMap();
				else if (wParam == VK_F5) ToggleFullscreen(hWnd);
			}
			return 0L;
		}
		if (g_title.isOpen()) {
			pressTitleKey(wParam, (HIWORD(lParam) & KF_REPEAT) != 0);
			return 0L;
		}
		// Handle any non-accelerated key commands
		// Esc belongs to the topmost overlay first; it leaves fullscreen only when no overlay is open.
		if (wParam == VK_ESCAPE && g_escapeConsumedByOverlay) {
			return 0L;
		}
		if (g_pauseMenu.isOpen() && (wParam < VK_F1 || wParam > VK_F12)) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				pressPauseKey(wParam);
			}
			return 0L;
		}
		if (wParam == 'P' && !g_gameCompleted) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				pauseGame();
			}
			return 0L;
		}
		if (wParam == VK_F2 || wParam == VK_F3) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				if (wParam == VK_F2) g_capture.photo();
				else g_capture.toggle();
			}
			return 0L;
		}
		if (wParam == VK_F5) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				ToggleFullscreen(hWnd);
			}
			return 0L;
		}
		if (g_landingIntro && wParam == VK_RETURN) {
			finishLandingIntro();
			return 0L;
		}
		if (g_briefingOpen && wParam == VK_RETURN) {
			closeBriefing();
			return 0L;
		}
		if (g_missionSummary.awaitingNextWorld() && wParam == VK_RETURN) {
			if (g_gameInfo) {
				showCampaignMap(missionsBefore(*g_gameInfo, g_mission.plan().nextWorld), ContinueStory);
			}
			else {
				ContinueStory();
			}
			return 0L;
		}
		if (wParam == VK_TAB) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				toggleMissionStatus();
			}
			return 0L;
		}
		if (g_missionSummary.enteringName() && wParam == VK_ESCAPE) {
			g_escapeConsumedByOverlay = true;
			g_missionSummary.skipName();
			return 0L;
		}

		if (g_missionSummary.awaitingRestart()) {
			if (wParam == 'Y') {
				RestartGameFromBeginning();
				return 0L;
			}
			if (wParam == 'N' && g_gameInfo) {
				showCampaignMap(g_gameInfo->places.size(), openTitle);
				return 0L;
			}
			if (wParam == 'N') {
				SendMessage(hWnd, WM_CLOSE, 0, 0);
				return 0L;
			}
		}

		if (handleElevatorSelectionKey(wParam, (HIWORD(lParam) & KF_REPEAT) != 0)) {
			if (wParam == VK_ESCAPE) {
				g_escapeConsumedByOverlay = true;
			}
			return 0L;
		}

		if (g_savePoints.panel().visible && wParam == VK_ESCAPE) {
			g_savePoints.cancel();
			g_escapeConsumedByOverlay = true;
			pushEventMessage("Recovery cancelled");
			return 0L;
		}

		if (wParam == VK_ESCAPE && g_fullscreen) {
			if ((HIWORD(lParam) & KF_REPEAT) == 0) {
				ToggleFullscreen(hWnd);
			}
			return 0L;
		}

		if (g_playerLife.gameOver && wParam == VK_RETURN) {
			RestartGameFromBeginning();
			return 0L;
		}
		switch (wParam) {
		case 'M':
			if ((HIWORD(lParam) & KF_REPEAT) == 0 && !g_missionSummary.enteringName()) {
				toggleGuideProjection();
			}
			return 0L;

		case 'F':
			if ((HIWORD(lParam) & KF_REPEAT) == 0 && !g_missionSummary.enteringName()) {
				switchFlashlight();
			}
			return 0L;

		case VK_F4:
			if (g_openGLRenderer && theWorldMap && theWorldMap->solarSkyMask()
				&& (HIWORD(lParam) & KF_REPEAT) == 0) {
				// Jump the game clock to the next of morning, noon, sunset and dusk; time keeps running from there.
				constexpr std::array hours{ 8.0, 12.0, 18.0, VirtualClock::startHour };
				constexpr std::array labels{ "Morning (08:00)", "Noon (12:00)", "Sunset (18:00)", "Dusk (19:30)" };
				const auto next = std::find_if(hours.begin(), hours.end(),
					[](double hour) { return hour > g_virtualClock.hours() + 1e-6; });
				const auto choice = next == hours.end() ? 0 : static_cast<std::size_t>(next - hours.begin());
				g_virtualClock.setHour(hours[choice]);
				g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
				pushEventMessage(labels[choice]);
			}
			return 0L;

		case VK_F6:
			g_showPerfHud = !g_showPerfHud;
			return 0L;

		case VK_F7:
			TogglePlayerImmortal();
			return 0L;

		case VK_F8:
			ToggleSoundEffects();
			return 0L;

		case VK_F9:
			ToggleBackgroundMusic();
			return 0L;

		case VK_F10:
			AdjustBackgroundMusicVolume(-5);
			return 0L;

		case VK_F11:
			AdjustBackgroundMusicVolume(5);
			return 0L;

		case VK_ESCAPE:
			// A held Esc must not open the quit dialog after leaving fullscreen.
			if ((HIWORD(lParam) & KF_REPEAT) != 0) {
				return 0L;
			}
			[[fallthrough]];
		case VK_F12:
			SendMessage(hWnd, WM_CLOSE, 0, 0);
			return 0L;
		default:
			break;
		}
		break;

	case WM_KEYUP:
		if (wParam == VK_ESCAPE) {
			g_escapeConsumedByOverlay = false;
		}
		break;

	case WM_KILLFOCUS:
		g_escapeConsumedByOverlay = false;
		break;

	case WM_DESTROY:
		g_capture.finish();
		if (g_windowedMenu) {
			DestroyMenu(std::exchange(g_windowedMenu, nullptr));
		}
		theWorldMap.reset();
		g_softwareRenderer.reset();
		g_openGLRenderer.reset();
		g_player.reset();
		g_arsenal = {};
		cancelLandingIntro();
		g_sceneSprites.clear();
		g_backgroundMusicPlayer.stop();
		DdxDevice::getInstance().releaseObjects();
		//ReleaseAllObjects();
		PostQuitMessage(0);
		break;

	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}


/* -------------------------------------------------------------------------- */

LRESULT CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message) {
	case WM_INITDIALOG:
		{
			std::string text = kAboutText;
			replaceAllInPlace(text, "\n", "\r\n");
			SetDlgItemTextA(hDlg, IDC_ABOUT_TEXT, text.c_str());
			SetWindowTextW(hDlg, wideText(translated("About...")).c_str());
		}
		return TRUE;

	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
			EndDialog(hDlg, LOWORD(wParam));
			return TRUE;
		}
		break;
	}
	return FALSE;
}


/* -------------------------------------------------------------------------- */

static void DbgTrace(HWND hWnd, LPCTSTR szError, ...)
{
	char szBuff[256];
	va_list vl;

	va_start(vl, szError);
	vsprintf(szBuff, szError, vl);
	//ReleaseAllObjects();

	DdxDevice::getInstance().releaseObjects();
	showMessage(hWnd, szBuff, g_szAppTitle, MB_OK);
	DestroyWindow(hWnd);
	va_end(vl);
}


/* -------------------------------------------------------------------------- */

static HRESULT InitInstance(HINSTANCE hInstance, int nCmdShow, bool fullscreen)
{
	WRCstRegisterClass(hInstance);

	const DWORD exStyle = WS_EX_TOPMOST;
	const DWORD windowStyle = WS_POPUPWINDOW | WS_CAPTION | WS_BORDER;
	RECT windowRect{
		0,
		0,
		static_cast<LONG>(std::round(RENDER_X_RES * g_projectionWindowScale)) + HUD_PANEL_X_RES,
		static_cast<LONG>(std::round(RENDER_Y_RES * g_projectionWindowScale)) + HUD_PANEL_Y_RES
	};
	AdjustWindowRectEx(&windowRect, windowStyle, TRUE, exStyle);
	const auto windowWidth = windowRect.right - windowRect.left;
	const auto windowHeight = windowRect.bottom - windowRect.top;

	// Create a window
	HWND hWnd = CreateWindowEx(
		exStyle,
		g_szAppWinClass,
		g_szAppTitle,
		windowStyle,
		0,
		0,
		windowWidth,
		windowHeight,
		NULL,
		NULL,
		hInstance,
		NULL
	);

	if (!hWnd) return FALSE;

	if (fullscreen) {
		ToggleFullscreen(hWnd);
	}
	ShowWindow(hWnd, nCmdShow);
	UpdateWindow(hWnd);
	SetFocus(hWnd);
	showLoadingScreen(hWnd);
	auto err = DdxDevice::getInstance().init(hWnd, false, X_RES, Y_RES);

	if (err != DdxDevice::error_t::Success) {
		DbgTrace(hWnd, "DdxDevice initialization failed");
		DdxDevice::getInstance().releaseObjects();
		DestroyWindow(hWnd);
	}

	g_hWnd = hWnd;

	// A Direct2D initialization failure leaves the DirectDraw presentation path available.
	g_presenter.init(hWnd);

	updateBackgroundMusicMenu();
	return S_OK;
}

