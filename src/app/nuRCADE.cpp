// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2018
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
#include "ActorSounds.h"
#include "ActorSystem.h"
#include "Arsenal.h"
#include "AssetPath.h"
#include "Checkpoint.h"
#include "Combat.h"
#include "EventText.h"
#include "Footing.h"
#include "GuideRoute.h"
#include "GuideYield.h"
#include "Hud.h"
#include "MapHologram.h"
#include "GdiHudCanvas.h"
#include "JsonFields.h"
#include "Lifts.h"
#include "LoadingScreen.h"
#include "Mission.h"
#include "Pickups.h"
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
#include "PlayerCapture.h"
#include "WinTextureLoader.h"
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
TCHAR g_szAppTitle[] = "nuRCADE Player";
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

struct LandingRamp {
	std::size_t modelIndex;
	std::array<float, 3> hinge;
	float axisX, axisZ;
	float closedAngle;

	ModelPose pose(float angle, float lift) const noexcept
	{
		const auto c = std::cos(angle);
		const auto s = std::sin(angle);
		const auto xz = (1 - c) * axisX * axisZ;
		ModelPose result{ modelIndex, {
			c + (1 - c) * axisX * axisX, s * axisZ, xz, 0,
			-s * axisZ, c, s * axisX, 0,
			xz, -s * axisX, c + (1 - c) * axisZ * axisZ, 0,
			0, 0, 0, 1
		} };
		// T(hinge) * R * T(-hinge) keeps the panel attached while it rotates.
		for (std::size_t i = 0; i < hinge.size(); ++i) {
			result.transform[12 + i] = hinge[i] - (result.transform[i] * hinge[0]
				+ result.transform[4 + i] * hinge[1] + result.transform[8 + i] * hinge[2]);
		}
		result.transform[13] += lift;
		return result;
	}
};

struct LandingIntro {
	Player camera;
	std::size_t modelIndex;
	std::optional<LandingRamp> ramp{};
	double elapsed = 0.0;
	bool dropshipAudio = false;
	std::stop_source audioStop;
};

static constexpr double kLandingDescentSeconds = 5.0;
static constexpr double kRampOpeningStart = kLandingDescentSeconds + 0.25;
static constexpr double kRampOpeningSeconds = 1.65;
static constexpr double kRampIntroSeconds = kRampOpeningStart + kRampOpeningSeconds + 0.65;
static std::optional<LandingIntro> g_landingIntro;
static constexpr std::string_view kDropshipAsset = "Tevy dropship";
static constexpr double kInitialFootstepDistance = 0.42;
static double g_footstepDistance = kInitialFootstepDistance;
static std::size_t g_footstepVariant = 0;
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
bool g_resetSimulationClock = false;
bool g_playerMovingThisFrame = false;

Arsenal g_arsenal;
PlayerKit g_playerKit;
HudImages g_hudImages;



struct GuideTips {
	bool map = false, hologram = false, radar = false, supplies = false, health = false, weapons = false;
};
GuideTips g_guideTips;

struct Companion {
	std::optional<GuideLift> lift;
	double speechDelay = 0;
	double cabinSide = 0;
	size_t index = kInvalidSpriteIndex;
	double cooldown = 0;
	std::string label;
	WorldMap::Point2d lastPlayer{}, next{};
	std::optional<WorldMap::Point2d> turn;
	std::vector<WorldMap::Point2d> route; // From the player to the destination.
	GuideYield yield;
	std::optional<WorldMap::Point2d> aside; // Where it steps to let the player pass.
	double behind = 0; // How far it is from the place where it should lead.
	double hold = 0; // Stays aside for a moment instead of squeezing past the player.
	double detour = 1; // The side it takes around the player and other bodies.
	double stuckSeconds = 0;
	double cabinDepth = GuideLift::seatDepth;
};
Companion g_companion;

// The floor map in the air above the guide.
struct GuideProjection {
	bool wanted = false; // The player switches it with M.
	Texture image;
	Hologram picture;
	double clock = 0;
	double repaint = 0;
	double steadySeconds = 0;
	double shift = 0;
	double lookedAway = 0;
};
GuideProjection g_guideProjection;

struct LeaderboardEntry {
	std::string name;
	int score = 0;
	double completionSeconds = 0.0;
};

struct CompletionSummaryState {
	bool active = false;
	bool countingComplete = false;
	bool enteringName = false;
	bool awaitingRestart = false;
	int counterStage = 0;
	int displayedEnemies = 0;
	int displayedItems = 0;
	int displayedDestroyedProps = 0;
	int displayedScore = 0;
	double tickSoundCooldown = 0.0;
	GameCompletionStats stats;
	double completionSeconds = 0.0;
	int itemPoints = 0;
	int enemyPoints = 0;
	int destructionPenalty = 0;
	int timeBonus = 0;
	int totalScore = 0;
	std::string playerName;
	std::vector<LeaderboardEntry> leaderboard;
};

Mission g_mission;
GameCheckpoint g_autoCheckpoint;
bool g_gameCompleted = false;
bool g_gameCompletedMessageShown = false;
double g_missionElapsedSeconds = 0.0;
CompletionSummaryState g_completionSummary;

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
	constexpr double kPi = 3.14159265358979323846;

	constexpr const char* kAboutText =
		"nuRCADE Player by antonino.calderone@gmail.com\r\n"
		"Copyright (C) 2005 - 2018 Antonino Calderone\r\n"
		"Licensed under the MIT License. See COPYING in the project root.\r\n"
		"\r\n"
		"Third-party demo audio resources:\r\n"
		"- bling1.mp3, key pickup: JustinBW @ FreeSound (2009), "
		"CC-BY-3.0, https://freesound.org/s/80921/\r\n"
		"- beep4.mp3, ammo pickup: KevanGC @ SoundBible (2010), "
		"CC0, http://soundbible.com/1645-Pling.html\r\n"
		"- beep5.mp3, medikit pickup: Soundwarf @ FreeSound (2017), "
		"CC0, https://freesound.org/s/387532/\r\n"
		"- beep6.mp3, computer/map pickup: kickhat @ FreeSound (2015), "
		"CC0, https://freesound.org/s/264446/\r\n"
		"- cannon2.mp3, super shotgun fire: Isaac200000 @ FreeSound (2013), "
		"CC0, https://freesound.org/s/184650/\r\n"
		"- cannon1.mp3, item explosion: nps.gov @ SoundBible (2009), "
		"CC0, http://soundbible.com/909-Cannon.html\r\n"
		"- punch1.mp3, enemy melee hit: Vladimir @ SoundBible (2011), "
		"CC0, http://soundbible.com/1952-Punch-Or-Whack.html\r\n"
		"\r\n"
		"The copied sound files keep their source license text beside them. "
		"See res/worlds/demo_embedded/ASSET_ATTRIBUTIONS.md for the same list.";

	std::string formatDouble(double value, int decimals);

	int clampInt(int value, int minValue, int maxValue) noexcept
	{
		return (std::min)(maxValue, (std::max)(minValue, value));
	}

	enum class SpeechSource { Event, Guide, Test };
	void pushEventMessage(const std::string& text, SpeechSource source = SpeechSource::Event)
	{
		if (text.empty()) {
			return;
		}

		addEvent(g_eventLog, source == SpeechSource::Guide ? "Guide: " + text : text, GetTickCount64());

		if (source == SpeechSource::Test || (source == SpeechSource::Guide ? g_guideSpeechEnabled : g_eventSpeechEnabled)) {
			std::string error;
			if (!g_textToSpeechPlayer.speak(text, &error)
				&& !g_textToSpeechWarningShown) {
				MessageBox(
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
	using FontHandle =
		std::unique_ptr<std::remove_pointer<HFONT>::type, GdiObjectDeleter>;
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
	HICON loadingLogo()
	{
		constexpr int size = 512;
		const auto resource = FindResource(nullptr, MAKEINTRESOURCE(IDR_LOADING_LOGO), RT_RCDATA);
		const auto data = resource ? LoadResource(nullptr, resource) : nullptr;
		return data ? CreateIconFromResourceEx(static_cast<BYTE*>(LockResource(data)),
			SizeofResource(nullptr, resource), TRUE, 0x00030000, size, size, LR_DEFAULTCOLOR) : nullptr;
	}

	void showLoadingScreen(HWND window)
	{
		static const auto logo = loadingLogo();
		g_loadingScreen = std::make_unique<LoadingScreen>(window, logo);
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
		const auto driver = "nuRCADE OpenGL " + renderer->driverDescription() + "\n";
		OutputDebugStringA(driver.c_str());
		return renderer;
	}

	void updateRendererMenuAndTitle() noexcept
	{
		const bool openGL = activeRendererBackend() == RendererBackend::OpenGL;
		SetWindowTextA(g_hWnd, openGL ? "nuRCADE Player [OpenGL]" : g_szAppTitle);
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

		const auto volumeText =
			"Volume &up\tF11 (" + std::to_string(g_backgroundMusicVolumePercent) + "%)";
		ModifyMenuA(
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

					auto label = displayName.empty()
						? std::string("Uncharted destination")
						: displayName;
					replaceAllInPlace(label, "&", "&&");
					const auto commandId = ID_DEV_LEVEL_FIRST
						+ static_cast<UINT>(g_developerLayerMenuIds.size());
					AppendMenuA(
						g_developerLayerMenu,
						MF_STRING,
						commandId,
						label.c_str());
					g_developerLayerMenuIds.push_back(layerId);
				}

				AppendMenuA(
					menu,
					MF_POPUP,
					reinterpret_cast<UINT_PTR>(g_developerLayerMenu),
					"&Level");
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

	void applyBackgroundMusicState(bool restart = false)
	{
		updateBackgroundMusicMenu();

		if (!g_backgroundMusicEnabled || g_backgroundMusicPath.empty()) {
			g_backgroundMusicPlayer.stop();
			return;
		}

		if (g_backgroundMusicPlayer.isOpen()
			&& g_backgroundMusicPlayer.currentPath() == g_backgroundMusicPath
			&& g_backgroundMusicCurrentLoop == g_backgroundMusicLoop
			&& !restart) {
			std::string error;
			if (!g_backgroundMusicPlayer.setVolumePercent(
				g_backgroundMusicVolumePercent,
				&error)
				&& !g_backgroundMusicWarningShown) {
				MessageBox(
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
				MessageBox(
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

		applyBackgroundMusicState(true);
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
			MessageBox(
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
			MessageBox(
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
			playSoundEffectFile(joinPath(baseDir, relativePath), volumePercent, stop);
		}
	}

	void updateFootsteps(Player::Point2d previousPosition, bool running)
	{
		if (!g_soundEffectsEnabled) {
			return;
		}
		const auto [x, y] = g_player->getPosition();
		const auto distance = std::hypot((x - previousPosition.first) / theWorldMap->getCellDx(),
			(y - previousPosition.second) / theWorldMap->getCellDy());
		if (distance <= 0.0) {
			return;
		}

		const auto stride = running ? 1.22 : 0.84;
		g_footstepDistance += distance;
		if (g_footstepDistance < stride) {
			return;
		}
		g_footstepDistance = std::fmod(g_footstepDistance, stride);

		using nu::rcade::FootstepMaterial;
		const WorldModelMesh* support = nullptr;
		theWorldMap->groundHeightAt(x, y, &support);
		auto material = theWorldMap->floorFootstepMaterialAt(x, y);
		if (support) {
			material = support->assetName == kDropshipAsset ? FootstepMaterial::Metal : support->footstepMaterial;
		}
		const char* name = nullptr;
		switch (material) {
		case FootstepMaterial::Silent: return;
		case FootstepMaterial::Stone: name = "stone"; break;
		case FootstepMaterial::Tile: name = "tile"; break;
		case FootstepMaterial::Metal: name = "metal"; break;
		case FootstepMaterial::Wood: name = "wood"; break;
		}

		const auto file = std::string("step-") + name + '-' + std::to_string(g_footstepVariant + 1) + ".ogg";
		g_footstepVariant = (g_footstepVariant + 1) % 3;
		const auto volume = running ? 62 : 52;
		if (!playSoundEffectFile(joinPath(currentWorldAssetBaseDir(), "effects/footsteps/" + file), volume)
			&& !g_bundledFootstepDir.empty()) {
			playSoundEffectFile(joinPath(g_bundledFootstepDir, file), volume);
		}
	}

	// Fades with the distance and behind walls.

	void playDoorOpeningEffects(const std::vector<WorldMap::DoorEvent>& events)
	{
		for (const auto& event : events) {
			if (event.type != WorldMap::DoorEvent::Type::OpeningStarted) {
				continue;
			}

			playDoorOpeningEffectAt(event.row, event.column);
		}
	}

	void playViewWeaponFireSound(const ViewWeapon& weapon)
	{
		if (!g_soundEffectsEnabled || weapon.fireSoundPath().empty()) {
			return;
		}

		std::string error;
		if (!SoundEffectPlayer::playOnce(weapon.fireSoundPath(), 100, &error)
			&& !g_soundEffectWarningShown) {
			MessageBox(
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

	bool pollKey(int virtualKey) noexcept
	{
		return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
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

	void drawDamageFlashOverlay(
		HDC targetDc,
		int videoPosX,
		int videoPosY,
		int renderWidth,
		int renderHeight) noexcept
	{
		if (!targetDc || g_playerLife.damageFlashSeconds <= 0.0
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
		BrushHandle redBrush(CreateSolidBrush(RGB(255, 0, 0)));
		if (!redBrush) {
			return;
		}

		FillRect(overlayDc.get(), &overlayRect, redBrush.get());

		BLENDFUNCTION blend{};
		blend.BlendOp = AC_SRC_OVER;
		blend.SourceConstantAlpha =
			static_cast<BYTE>(std::round(255.0 * g_playerLife.damageFlashOpacity()));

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

	double rayToRadians(const Player& player, int ray) noexcept
	{
		return static_cast<double>(normalizeRay(ray, player))
			/ static_cast<double>(player.deg360())
			* kPi * 2.0;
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
			g_sceneSprites.get(g_companion.index));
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

	std::string leaderboardFilePath()
	{
		const auto* localAppData = std::getenv("LOCALAPPDATA");
		const auto base = localAppData != nullptr && *localAppData != '\0'
			? std::string(localAppData)
			: g_currentWorldDir;
		const auto directory = joinPath(base, "nuRCADE");
		CreateDirectoryA(directory.c_str(), nullptr);
		return joinPath(directory, "leaderboard.json");
	}

	std::vector<LeaderboardEntry> loadLeaderboard()
	{
		std::vector<LeaderboardEntry> entries;
		std::ifstream input(leaderboardFilePath());
		if (!input.is_open()) {
			return entries;
		}

		try {
			nlohmann::json document;
			input >> document;
			if (document.is_array()) {
				for (const auto& item : document) {
					if (!item.is_object()) {
						continue;
					}

					entries.push_back({
						item.value("name", std::string("PLAYER")),
						item.value("score", 0),
						item.value("completionSeconds", 0.0)
					});
				}
			}
		}
		catch (...) {
			entries.clear();
		}

		std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
			if (left.score != right.score) {
				return left.score > right.score;
			}
			return left.completionSeconds < right.completionSeconds;
		});
		if (entries.size() > 5) {
			entries.resize(5);
		}
		return entries;
	}

	void saveLeaderboard(const std::vector<LeaderboardEntry>& entries)
	{
		nlohmann::json document = nlohmann::json::array();
		for (const auto& entry : entries) {
			document.push_back({
				{ "name", entry.name },
				{ "score", entry.score },
				{ "completionSeconds", entry.completionSeconds }
			});
		}

		std::ofstream output(leaderboardFilePath(), std::ios::trunc);
		if (output.is_open()) {
			output << document.dump(2);
		}
	}

	bool completionScoreQualifies(const CompletionSummaryState& summary) noexcept
	{
		if (summary.leaderboard.size() < 5) {
			return true;
		}

		const auto& last = summary.leaderboard.back();
		return summary.totalScore > last.score
			|| (summary.totalScore == last.score
				&& summary.completionSeconds < last.completionSeconds);
	}

	void beginCompletionSummary()
	{
		g_completionSummary = {};
		auto& summary = g_completionSummary;
		summary.active = true;
		summary.stats = g_mission.stats(g_combat);
		summary.completionSeconds = g_missionElapsedSeconds;
		summary.enemyPoints = summary.stats.killedEnemies * 500;
		summary.itemPoints = summary.stats.acquiredItems * 100;
		summary.destructionPenalty = summary.stats.destroyedProps * 150;
		summary.timeBonus = (std::max)(
			0,
			1800 - static_cast<int>(std::floor(summary.completionSeconds))) * 5;
		summary.totalScore = (std::max)(
			0,
			5000 + summary.enemyPoints + summary.itemPoints
			+ summary.timeBonus - summary.destructionPenalty);
		summary.leaderboard = loadLeaderboard();
	}

	bool advanceCompletionCounter(int& displayed, int target)
	{
		if (displayed >= target) {
			return false;
		}

		const auto step = (std::max)(1, target / 24);
		displayed = (std::min)(target, displayed + step);
		return true;
	}

	void updateCompletionSummary(double deltaSeconds)
	{
		auto& summary = g_completionSummary;
		if (!summary.active || summary.countingComplete || deltaSeconds <= 0.0) {
			return;
		}

		summary.tickSoundCooldown = maxDouble(0.0, summary.tickSoundCooldown - deltaSeconds);
		bool changed = false;
		switch (summary.counterStage) {
		case 0:
			changed = advanceCompletionCounter(
				summary.displayedEnemies,
				summary.stats.killedEnemies);
			if (!changed) {
				++summary.counterStage;
			}
			break;
		case 1:
			changed = advanceCompletionCounter(
				summary.displayedItems,
				summary.stats.acquiredItems);
			if (!changed) {
				++summary.counterStage;
			}
			break;
		case 2:
			changed = advanceCompletionCounter(
				summary.displayedDestroyedProps,
				summary.stats.destroyedProps);
			if (!changed) {
				++summary.counterStage;
			}
			break;
		default:
			changed = advanceCompletionCounter(summary.displayedScore, summary.totalScore);
			if (!changed) {
				summary.countingComplete = true;
				summary.enteringName = completionScoreQualifies(summary);
				summary.awaitingRestart = !summary.enteringName;
			}
			break;
		}

		if (changed && summary.tickSoundCooldown <= 0.0) {
			playWorldSoundEffect(Combat::rangedAttackSound, 38);
			summary.tickSoundCooldown = 0.075;
		}
	}

	void submitCompletionLeaderboardName()
	{
		auto& summary = g_completionSummary;
		if (!summary.enteringName) {
			return;
		}

		if (summary.playerName.empty()) {
			summary.playerName = "PLAYER";
		}
		summary.leaderboard.push_back({
			summary.playerName,
			summary.totalScore,
			summary.completionSeconds
		});
		std::sort(
			summary.leaderboard.begin(),
			summary.leaderboard.end(),
			[](const auto& left, const auto& right) {
				if (left.score != right.score) {
					return left.score > right.score;
				}
				return left.completionSeconds < right.completionSeconds;
			});
		if (summary.leaderboard.size() > 5) {
			summary.leaderboard.resize(5);
		}
		saveLeaderboard(summary.leaderboard);
		summary.enteringName = false;
		summary.awaitingRestart = true;
	}

	std::string formatCompletionTime(double seconds)
	{
		const auto totalSeconds = (std::max)(0, static_cast<int>(std::round(seconds)));
		const auto minutes = totalSeconds / 60;
		const auto remainder = totalSeconds % 60;
		char text[32]{};
		std::snprintf(text, sizeof(text), "%02d:%02d", minutes, remainder);
		return text;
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

		g_autoCheckpoint.restore(currentProgress(), g_companion.index);
		g_playerLife.stats.health = clampDouble(
			g_playerLife.stats.health,
			1.0,
			maxDouble(1.0, g_playerLife.stats.maxHealth));
		g_playerLife.damageFlashSeconds = 0.0;
		g_playerLife.revive();
		g_resetSimulationClock = true;
		pushEventMessage("Recovery data restored");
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

		switch (g_playerLife.update(deltaSeconds, PlayerLife::energyDrainPerSecond)) {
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
		if (g_gameCompleted || !g_mission.goal().configured
			|| !g_player || !theWorldMap
			|| g_activeLayerId != g_mission.goal().layerId) {
			return;
		}

		if (!g_mission.goal().requiredKey.empty()
			&& !g_playerKit.hasKey(g_mission.goal().requiredKey)) {
			return;
		}

		const auto& player = *g_player;
		const auto playerRow = player.getRow(theWorldMap->getCellDy());
		const auto playerColumn = player.getCol(theWorldMap->getCellDx());
		if (playerRow != g_mission.goal().row
			|| playerColumn != g_mission.goal().column) {
			return;
		}

		g_gameCompleted = true;
		beginCompletionSummary();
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

	void updateSavePointInteraction()
	{
		if (!g_player || !theWorldMap
			|| !g_playerLife.alive()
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
		COLORREF color) noexcept
	{
		SetBkMode(hdc, TRANSPARENT);
		SetTextColor(hdc, color);
		TextOutA(hdc, x, y, text.c_str(), static_cast<int>(text.size()));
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

	struct GuideTarget {
		WorldMap::Point2d position;
		std::string label;
		std::string message;
		bool waitForPickup = false;
	};

	std::optional<GuideTarget> guideTarget()
	{
		const auto cell = theWorldMap->getCellDx();
		const auto center = [cell](int col, int row) {
			return WorldMap::Point2d{ (col + 0.5) * cell, (row + 0.5) * cell };
		};
		for (const auto& item : g_combat.props) {
			if (item.name == "shuttle_pistol" && !item.consumed) {
				const auto* pistol = g_sceneSprites.get(item.spriteIndex);
				if (pistol && pistol->visible) {
					return GuideTarget{ { pistol->x, pistol->y }, "Pick up the pistol",
						"Walk over the pistol to pick it up.", true };
				}
			}
		}

		// In the coastal facility, green unlocks the lab, red the library, blue the vault.
		std::string destination = g_mission.goal().layerId;
		std::string key;
		for (const auto* color : { "green", "red", "blue" }) {
			const auto found = g_mission.keyLayers().find(color);
			if (found != g_mission.keyLayers().end() && !g_playerKit.hasKey(color)) {
				key = color;
				destination = found->second;
				break;
			}
		}
		if (destination == g_activeLayerId) {
			if (key.empty()) {
				return GuideTarget{ center(g_mission.goal().column, g_mission.goal().row), "Reach the vault",
					"We made it. Follow me to the vault." };
			}
			for (const auto& item : g_combat.props) {
				if (item.consumed || !isKeyPickup(item) || item.keyId != key) continue;
				if (const auto* pickup = g_sceneSprites.get(item.spriteIndex)) {
					return GuideTarget{ { pickup->x, pickup->y }, "Find the " + key + " key",
						"Follow me. I'll show you where the " + key + " key is." };
				}
			}
		}
		for (const auto& trip : g_lifts.transitions()) {
			if (trip.fromLayer != g_activeLayerId || trip.toLayer != destination || !trip.hasTriggerCell) continue;
			const auto floor = g_lifts.displayName(destination);
			std::string message = "Take the lift to " + floor + ".";
			if (g_activeLayerId == "level_roof"
				&& theWorldMap->groundHeightAt(g_player->getX(), g_player->getY()) > 0) {
				message = "Down the ramp. Watch for guards. " + message;
			}
			else if (!key.empty()) message += " The " + key + " key is there.";
			return GuideTarget{ center(trip.triggerColumn, trip.triggerRow), "Lift to " + floor, message };
		}
		return std::nullopt;
	}

	void guideSays(const std::string& message)
	{
		pushEventMessage(message, SpeechSource::Guide);
		g_companion.speechDelay = 8.0;
		if (g_guideSpeechEnabled) g_actorSounds.speechSecondsRemaining = 5.0;
	}

	void offerGuideTip()
	{
		if (g_companion.speechDelay > 0 || g_actorSounds.speechSecondsRemaining > 0 || g_lifts.panel().visible) return;
		if (!g_guideTips.health && g_playerLife.stats.health < g_playerLife.stats.maxHealth - 0.5) {
			g_guideTips.health = true;
			guideSays("You're hurt. Walk over a first aid kit to restore energy.");
		}
		else if (!g_guideTips.weapons && g_arsenal.active()) {
			g_guideTips.weapons = true;
			guideSays("Walk over weapons to collect them. Use the number keys to switch weapons.");
		}
		else if (!g_playerKit.mapUnlocked && !g_guideTips.map) {
			g_guideTips.map = true;
			guideSays("Walk up to a computer to unlock the floor map. It appears automatically.");
		}
		else if (g_playerKit.mapUnlocked && g_openGLRenderer && !g_guideProjection.wanted && !g_guideTips.hologram) {
			g_guideTips.hologram = true;
			guideSays("Press M and I will project the map for you.");
		}
		else if (g_playerKit.mapUnlocked && !g_playerKit.mapShowsActors && !g_guideTips.radar) {
			g_guideTips.radar = true;
			guideSays("Find a second computer to show enemies and keys on the map.");
		}
		else if (g_playerKit.mapShowsActors && !g_playerKit.mapShowsSupplies && !g_guideTips.supplies) {
			g_guideTips.supplies = true;
			guideSays("A third computer will show first aid kits and weapons on the map.");
		}
	}

	std::optional<GuideLift> findGuideLift()
	{
		const auto cell = static_cast<double>(theWorldMap->getCellDx());
		for (const auto& trip : g_lifts.transitions()) {
			if (trip.fromLayer != g_activeLayerId || !trip.hasTriggerCell) continue;
			const auto* block = theWorldMap->blockAtCell(trip.triggerRow, trip.triggerColumn);
			if (!block || !block->door.enabled || block->walls.empty()) continue;
			const auto& faces = block->walls.front().facesEnabled;
			if (std::count(faces.begin(), faces.end(), true) != 1) continue;
			constexpr WorldMap::Point2d normals[] = { {0,-1}, {1,0}, {0,1}, {-1,0} };
			const auto face = std::find(faces.begin(), faces.end(), true) - faces.begin();
			return GuideLift{ { (trip.triggerColumn + 0.5) * cell, (trip.triggerRow + 0.5) * cell },
				normals[face], cell };
		}
		return std::nullopt;
	}

	bool guidePositionFree(const Sprite& robot, WorldMap::Point2d p)
	{
		const auto& lift = g_companion.lift;
		return !(lift && lift->blocks(p, p, robot.collisionRadius))
			&& !theWorldMap->blocksMovement(p, p, robot.collisionRadius, WorldMap::DoorPolicy::GuidePlan)
			&& !g_sceneSprites.bodyBlocksPath(p, p, robot.collisionRadius, &robot);
	}

	std::optional<WorldMap::Point2d> liftWaitingSpot(const Sprite& robot, const GuideLift& lift)
	{
		const auto side = (robot.y - lift.center.second) * lift.outward.first
			- (robot.x - lift.center.first) * lift.outward.second;
		const double preferred = side < 0 ? -1 : 1;
		// The vault corridor turns immediately outside the lift.
		for (double forward : { 1.45, 1.0, 1.8, 2.0 }) {
			for (double offset : { preferred, -preferred }) {
				const auto p = lift.outside(forward, 0.85 * offset);
				if (guidePositionFree(robot, p) && !theWorldMap->blocksMovement(
					lift.outside(forward, 0), p, robot.collisionRadius)) return p;
			}
		}
		return std::nullopt;
	}

	bool placeCompanion(Sprite& robot, WorldMap::Point2d player)
	{
		const auto free = [&](WorldMap::Point2d p) {
			return guidePositionFree(robot, p) && !theWorldMap->blocksMovement(p, p, robot.collisionRadius);
		};
		const auto& lift = g_companion.lift;
		if (lift && lift->contains(player)) {
			const auto preferred = g_companion.cabinSide != 0 ? g_companion.cabinSide : lift->boardingSide(player, {robot.x, robot.y});
			for (double sign : { preferred, -preferred }) {
				const auto seat = lift->seat(sign);
				if (theWorldMap->blocksMovement(seat, seat, robot.collisionRadius)
					|| g_sceneSprites.bodyBlocksPath(seat, seat, robot.collisionRadius, &robot)) continue;
				g_companion.cabinSide = sign;
				robot.x = seat.first;
				robot.y = seat.second;
				return true;
			}
		}
		if (lift && lift->blocks(player, player, 0)) {
			if (const auto spot = liftWaitingSpot(robot, *lift)) {
				robot.x = spot->first;
				robot.y = spot->second;
				return true;
			}
		}
		// Prefer the authored seat in the ship. Elevator arrivals and restores
		// can put the companion at the player's coordinates.
		if (!free({ robot.x, robot.y })) {
			const auto cell = theWorldMap->getCellDx();
			for (double radius : { 0.48, 0.75, 1.0 }) {
				for (int i = 0; i < 16; ++i) {
					const auto angle = i * kPi / 8;
					WorldMap::Point2d p{ player.first + radius * cell * std::cos(angle),
						player.second + radius * cell * std::sin(angle) };
					if (!free(p) || theWorldMap->blocksMovement(player, p, robot.collisionRadius)) continue;
					robot.x = p.first;
					robot.y = p.second;
					return true;
				}
			}
			return false;
		}
		return true;
	}

	// An enemy that can reach the player from close by.
	std::optional<WorldMap::Point2d> nearbyThreat(WorldMap::Point2d player)
	{
		for (const auto& actor : g_combat.actors) {
			const auto* enemy = g_sceneSprites.get(actor.spriteIndex);
			if (actor.dead || actor.attackDamage <= 0 || !enemy || !enemy->visible) continue;
			const WorldMap::Point2d threat{ enemy->x, enemy->y };
			if (std::hypot(threat.first - player.first, threat.second - player.second) > 2.0 * theWorldMap->getCellDx()
				|| theWorldMap->blocksAttack(player, threat)) continue;
			return threat;
		}
		return std::nullopt;
	}

	void updateCompanion(double seconds)
	{
		auto& guide = g_companion;
		if (guide.index == kInvalidSpriteIndex || !g_player || !theWorldMap || g_gameCompleted) return;
		auto* robot = g_sceneSprites.get(guide.index);
		if (!robot) return;
		const auto player = g_player->getPosition();
		if (!robot->visible) {
			guide.lift = findGuideLift();
			if (!placeCompanion(*robot, player)) return;
			robot->visible = true;
			guide.cooldown = 0;
			guide.label.clear();
			guide.yield = GuideYield(theWorldMap->getCellDx());
		}
		guide.yield.observe(player, seconds);
		const WorldMap::Point2d here{ robot->x, robot->y };
		const auto cell = theWorldMap->getCellDx();
		const auto distance = [](auto a, auto b) { return std::hypot(a.first - b.first, a.second - b.second); };
		// Once the player has entered, follow along the side, then wait for
		// them to leave first. The ordinary route reserves the entire doorway.
		const auto* cabin = guide.lift ? &*guide.lift : nullptr;
		const bool aboard = cabin && cabin->contains(player);
		if (aboard && !guide.cabinSide) {
			guide.cabinSide = cabin->boardingSide(player, here);
			guide.cooldown = 0;
		}
		if (!aboard && guide.cabinSide && (!cabin || !cabin->blocks(here, here, robot->collisionRadius))) {
			guide.cabinSide = 0;
			guide.cooldown = 0;
		}
		guide.speechDelay -= seconds;
		guide.cooldown -= seconds;
		const bool refreshRoute = guide.cooldown <= 0.0;
		if (refreshRoute) {
			guide.cooldown = 0.25;
			const auto goal = guideTarget();
			if (!goal) {
				guide.label.clear();
				guide.route.clear();
				guide.next = here;
				return;
			}
			const bool changed = goal->label != guide.label;
			if (changed) {
				guide.label = goal->label;
				guideSays(goal->message);
			}
			else {
				offerGuideTip();
			}
			if (changed || distance(guide.lastPlayer, player) > 0.12 * cell) {
				guide.lastPlayer = player;
				guide.route = guideRoute(*theWorldMap, player, goal->position);
				guide.turn = guide.route.empty() ? std::nullopt : std::optional{ guide.route.front() };
			}
			// Lead by at most a few steps. Rejoin the player if they take a detour.
			auto lead = player;
			if (guide.turn && distance(here, player) < 2.5 * cell) {
				// Go past the next turn when the player can still see the guide there.
				auto from = player;
				auto left = 1.4 * cell;
				WorldMap::Point2d across{};
				for (const auto& corner : guide.route) {
					const auto length = distance(from, corner);
					if (length <= 0) continue;
					const auto fraction = (std::min)(1.0, left / length);
					const WorldMap::Point2d ahead{ from.first + fraction * (corner.first - from.first),
						from.second + fraction * (corner.second - from.second) };
					if (from != player && theWorldMap->blocksLineOfSight(player, ahead)) break;
					lead = ahead;
					across = { -(corner.second - from.second) / length, (corner.first - from.first) / length };
					from = corner;
					left -= length;
					if (left <= 0) break;
				}
				// Walk along one side, so the way ahead stays free.
				const auto side = (here.first - lead.first) * across.first + (here.second - lead.second) * across.second < 0 ? -1.0 : 1.0;
				for (const double sign : { side, -side }) {
					const WorldMap::Point2d lane{ lead.first + sign * 0.22 * cell * across.first, lead.second + sign * 0.22 * cell * across.second };
					if (!guidePositionFree(*robot, lane) || theWorldMap->blocksMovement(lead, lane,
						robot->collisionRadius, WorldMap::DoorPolicy::GuidePlan)) continue;
					lead = lane;
					break;
				}
			}
			// The HUD still points into the cabin. Only the robot waits outside.
			const auto* lift = guide.lift ? &*guide.lift : nullptr;
			const bool approachingLift = lift && goal->position == lift->center
				&& distance(player, lift->center) < 2.8 * cell;
			if (!goal->waitForPickup && !approachingLift && distance(lead, goal->position) < 0.4 * cell) {
				const auto heading = std::atan2(lead.second - player.second, lead.first - player.first);
				for (double offset : { kPi / 2, -kPi / 2, 0.0, kPi }) {
					const WorldMap::Point2d side{ goal->position.first + 0.42 * cell * std::cos(heading + offset),
						goal->position.second + 0.42 * cell * std::sin(heading + offset) };
					if (theWorldMap->blocksMovement(goal->position, side, robot->collisionRadius)
						|| g_sceneSprites.bodyBlocksPath(side, side, robot->collisionRadius, robot)) continue;
					lead = side;
					break;
				}
			}
			if (guide.cabinSide) {
				guide.next = here; // The boarding waypoints below replace ordinary routing.
			}
			else if (goal->waitForPickup) {
				guide.next = here; // Leave the weapon visible on the cabin floor.
			}
			else {
				// Yield the lane to approaching enemies. The guide is never a combat target.
				if (const auto threat = nearbyThreat(player)) {
					const auto heading = std::atan2(threat->second - player.second, threat->first - player.first);
					const auto lateral = (here.second - player.second) * std::cos(heading)
						- (here.first - player.first) * std::sin(heading);
					const auto side = lateral < 0 ? -1.0 : 1.0;
					for (double sign : { side, -side }) {
						const WorldMap::Point2d perch{ player.first - sign * 0.52 * cell * std::sin(heading),
							player.second + sign * 0.52 * cell * std::cos(heading) };
						if (theWorldMap->blocksMovement(player, perch, robot->collisionRadius)
							|| g_sceneSprites.bodyBlocksPath(here, perch, robot->collisionRadius, robot)) continue;
						lead = perch;
						break;
					}
				}
				if (lift && (approachingLift || lift->blocks(lead, lead, robot->collisionRadius))) {
					lead = liftWaitingSpot(*robot, *lift).value_or(here);
				}
				// A player waypoint near a jamb may be outside the guide's narrower lane.
				if (!guidePositionFree(*robot, lead)) {
					const auto original = lead;
					lead = here;
					for (double step : { 0.15, 0.3, 0.45 }) {
						for (int i = 0; i < 8; ++i) {
							const auto angle = i * kPi / 4;
							const WorldMap::Point2d p{ original.first + cell * step * std::cos(angle),
								original.second + cell * step * std::sin(angle) };
							if (!guidePositionFree(*robot, p)) continue;
							lead = p;
							break;
						}
						if (lead != here) break;
					}
				}
				// Do not squeeze in beside a player who stands at the destination.
				if (guide.yield.inTheWay(lead, robot->collisionRadius) && distance(here, player) < 1.3 * cell
					&& !guide.yield.inTheWay(here, robot->collisionRadius)) lead = here;
				guide.behind = distance(here, lead);
				const auto path = guideRoute(*theWorldMap, here, lead, robot->collisionRadius, lift);
				guide.next = path.empty() ? here : path.front();
			}
		}
		if (cabin && guide.cabinSide) {
			const auto lane = GuideLift::laneOffset * guide.cabinSide;
			const auto forward = cabin->forward(here);
			if (aboard) {
				if (forward > 1.65 || std::abs(cabin->side(here)) > 1.4) {
					if (refreshRoute) {
						const auto route = guideRoute(*theWorldMap, here, cabin->outside(1.0, lane));
						guide.next = route.empty() ? here : route.front();
					}
				}
				else if (forward > 0.85 && std::abs(cabin->side(here) - lane) > 0.05) {
					guide.next = cabin->outside(0.9, lane);
				}
				else {
					// Any corner will do. Change it when the player needs the space.
					auto best = guide.yield.clearance(cabin->seat(guide.cabinSide, guide.cabinDepth)) + 0.05 * cell;
					for (const double side : { guide.cabinSide, -guide.cabinSide }) {
						for (const double depth : { GuideLift::seatDepth, -GuideLift::seatDepth }) {
							const auto corner = cabin->seat(side, depth);
							const auto room = guide.yield.clearance(corner);
							if (room <= best || theWorldMap->blocksMovement(corner, corner, robot->collisionRadius)) continue;
							best = room;
							guide.cabinSide = side;
							guide.cabinDepth = depth;
						}
					}
					guide.next = cabin->seat(guide.cabinSide, guide.cabinDepth);
				}
			}
			else if (forward < 0.88) {
				guide.next = cabin->outside(0.95, lane);
			}
			else if (const auto spot = liftWaitingSpot(*robot, *cabin)) {
				guide.next = *spot;
			}
			else guide.next = cabin->outside(1.45, lane);
		}
		const auto radius = robot->collisionRadius;
		const bool inLiftLane = guide.lift && guide.lift->blocks(here, here, radius);
		const auto bodyBetween = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
			return g_sceneSprites.bodyBlocksPath(from, to, radius, robot, false);
		};
		const auto wallBetween = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
			if (theWorldMap->blocksMovement(from, to, radius)) return true;
			return !guide.cabinSide && ((guide.lift && !inLiftLane && guide.lift->blocks(from, to, radius))
				|| theWorldMap->blocksMovement(from, to, radius, WorldMap::DoorPolicy::GuideStep));
		};
		const auto open = [&](WorldMap::Point2d from, WorldMap::Point2d to) {
			return !wallBetween(from, to) && !bodyBetween(from, to);
		};

		// Step back or aside when the player walks up to the guide.
		auto next = guide.next;
		guide.hold -= seconds;
		if (guide.cabinSide) guide.aside.reset();
		else {
			const auto arrived = [&] { return distance(here, *guide.aside) < 0.035 * cell; };
			if (guide.yield.inTheWay(here, radius)) {
				// Finish a step that still helps, instead of hesitating in front of a player who turns.
				if (!guide.aside || arrived() || !open(here, *guide.aside)
					|| guide.yield.clearance(*guide.aside) < guide.yield.clearance(here) + 0.1 * cell) {
					guide.aside = guide.yield.retreat(here, open);
				}
				// Wait for a player who stands still. Overtake one who walks on.
				guide.hold = guide.yield.playerSpeed() > 0.8 * cell ? 0.2 : 0.8;
			}
			else if (guide.aside && (arrived() || !open(here, *guide.aside))) guide.aside.reset();
			if (guide.aside) next = *guide.aside;
			else if (guide.hold > 0 && distance(here, player) < 0.9 * cell) next = here;
		}

		const auto remaining = distance(here, next);
		const bool walking = remaining > 0.035 * cell;
		// The next turn of a longer way. Do not stop there until the regular refresh.
		if (!walking && !guide.aside && guide.hold <= 0 && guide.behind > 0.1 * cell && guide.cooldown < 0.17) guide.cooldown = 0;
		const auto facing = walking && !guide.aside ? next : player;
		robot->facingRadians = std::atan2(facing.second - here.second, facing.first - here.first);
		robot->setAnimationOrFallback(walking ? "walk" : "idle", "idle");
		if (!walking) return;

		// Faster than the player, also when they run.
		const auto speed = std::clamp((std::max)(3.0 * guide.behind,
			1.3 * guide.yield.playerSpeed() + (guide.aside ? 1.5 * cell : 0.0)), 2.5 * cell, 7.0 * cell);
		const auto length = (std::min)(remaining, seconds * speed);
		const auto heading = std::atan2(next.second - here.second, next.first - here.first);
		const auto toward = [&](double turn) {
			return WorldMap::Point2d{ here.first + length * std::cos(heading + turn), here.second + length * std::sin(heading + turn) };
		};
		const auto crowds = [&](WorldMap::Point2d to) {
			return !guide.aside && !guide.cabinSide && guide.yield.inTheWay(to, radius)
				&& guide.yield.clearance(to) < guide.yield.clearance(here);
		};
		const auto step = [&](double turn) {
			const auto to = toward(turn);
			if (!open(here, to) || crowds(to)) return false;
			robot->x = to.first;
			robot->y = to.second;
			return true;
		};
		if (step(0)) {
			guide.stuckSeconds = 0;
			return;
		}
		// Wait at a closed door. Only go around the player and moving bodies.
		if (!bodyBetween(here, toward(0)) && !crowds(toward(0))) return;
		for (const double turn : { kPi / 6, kPi / 3, kPi / 2 }) {
			if (step(guide.detour * turn)) return;
		}
		guide.stuckSeconds += seconds;
		if (guide.stuckSeconds > 0.5) {
			guide.stuckSeconds = 0;
			guide.detour = -guide.detour;
		}
	}

	// The map opens above the guide once a computer has unlocked it.
	void updateGuideProjection(double seconds)
	{
		auto& projection = g_guideProjection;
		auto& picture = projection.picture;
		const auto* robot = g_sceneSprites.get(g_companion.index);
		if (!robot || !g_player || !theWorldMap) {
			picture = {};
			return;
		}
		const auto cell = static_cast<double>(theWorldMap->getCellDx());
		const auto player = g_player->getPosition();
		const WorldMap::Point2d here{ robot->x, robot->y };
		const auto dx = here.first - player.first, dy = here.second - player.second;
		const auto away = std::hypot(dx, dy) / cell;
		const bool shows = projection.wanted && g_openGLRenderer && g_playerKit.mapUnlocked && robot->visible && g_playerLife.alive()
			&& !g_gameCompleted && !g_lifts.ride() && away > 0.25 && away < 3.5
			&& !theWorldMap->blocksLineOfSight(player, here) && !nearbyThreat(player);
		// A corner or a step aside does not make it flicker.
		projection.steadySeconds = std::clamp(projection.steadySeconds + (shows ? seconds : -seconds), 0.0, 0.5);
		const bool opening = shows ? projection.steadySeconds > 0.2 : projection.wanted && projection.steadySeconds > 0;
		picture.opacity = std::clamp(picture.opacity + (opening ? 3.0 : -5.0) * seconds, 0.0, 1.0);
		if (picture.opacity <= 0) {
			picture.image = nullptr;
			projection.repaint = 0;
			return;
		}

		const auto heading = rayToRadians(*g_player, g_player->getAlpha() + g_player->degHalfVisual());
		const WorldMap::Point2d right{ -std::sin(heading), std::cos(heading) };
		// Smaller when it is close. It opens upward from the lens.
		const auto width = std::clamp(0.4 * away, 0.2, 0.5) * cell * (0.3 + 0.7 * picture.opacity);
		// Beside a wall, the picture moves toward the middle of the room.
		const auto fits = [&](double shift) {
			for (const double edge : { -0.5, 0.5 }) {
				const auto offset = shift * cell + edge * width;
				if (theWorldMap->blocksMovement(here, { here.first + offset * right.first, here.second + offset * right.second }, 0.02 * cell))
					return false;
			}
			return true;
		};
		double shift = 0;
		for (const double candidate : { 0.0, 0.07, -0.07, 0.14, -0.14, 0.2, -0.2 }) {
			if (!fits(candidate)) continue;
			shift = candidate;
			break;
		}
		projection.shift += (shift - projection.shift) * (std::min)(1.0, 8 * seconds);
		picture.x = here.first + projection.shift * cell * right.first;
		picture.y = here.second + projection.shift * cell * right.second;
		picture.width = width;
		picture.height = width * kHologramHeight / kHologramWidth;
		picture.bottom = theWorldMap->groundHeightAt(here.first, here.second) + robot->verticalOffset + 0.8 * robot->scale;

		const auto angle = std::remainder(std::atan2(dy, dx) - heading, 2 * kPi);
		projection.lookedAway = std::abs(angle) < 0.5 ? 0 : projection.lookedAway + seconds;

		projection.clock += seconds;
		projection.repaint -= seconds;
		if (projection.repaint <= 0) {
			projection.repaint = 1.0 / 20;
			paintMapHologram(projection.image, currentMinimapView(), g_companion.route, projection.clock);
		}
		picture.image = &projection.image;
	}

	void toggleGuideProjection()
	{
		if (!g_openGLRenderer || g_companion.index == kInvalidSpriteIndex || !g_playerLife.alive() || g_gameCompleted) return;
		if (!g_playerKit.mapUnlocked) {
			pushEventMessage("Find a computer to unlock the map");
			return;
		}
		g_guideProjection.wanted = !g_guideProjection.wanted;
		g_guideTips.hologram = true;
	}

	// The corner map returns while the player fights or looks elsewhere.
	bool mapIsProjected()
	{
		const auto& picture = g_guideProjection.picture;
		return picture.image && picture.opacity > 0.5 && g_guideProjection.lookedAway < 0.25;
	}

	std::string guideDirection()
	{
		if (!g_companion.turn) return "Route blocked";
		const auto [x, y] = g_player->getPosition();
		const auto [tx, ty] = *g_companion.turn;
		if (std::hypot(tx - x, ty - y) < 0.32 * theWorldMap->getCellDx()) return "Here";
		const auto heading = rayToRadians(*g_player, normalizeRay(g_player->getAlpha() + g_player->degHalfVisual(), *g_player));
		const auto angle = std::remainder(std::atan2(ty - y, tx - x) - heading, 2 * std::numbers::pi);
		if (std::abs(angle) > 2.5) return "Turn around";
		if (std::abs(angle) < 0.35) return "Straight ahead";
		return angle > 0 ? "Turn right" : "Turn left";
	}

	void drawCompletionSummaryPanel(HDC hdc, const RECT& viewport) noexcept
	{
		const auto& summary = g_completionSummary;
		const auto viewportWidth = static_cast<int>(viewport.right - viewport.left);
		const auto viewportHeight = static_cast<int>(viewport.bottom - viewport.top);
		if (!hdc || !summary.active || viewportWidth < 360 || viewportHeight < 360) {
			return;
		}

		static FontHandle titleFont(CreateFontA(
			-30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
			ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"));
		static FontHandle bodyFont(CreateFontA(
			-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
			ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas"));
		const auto panelWidth = (std::min)(680, viewportWidth - 40);
		const auto desiredHeight = summary.countingComplete ? 650 : 430;
		const auto panelHeight = (std::min)(desiredHeight, viewportHeight - 30);
		RECT panel{
			viewport.left + (viewportWidth - panelWidth) / 2,
			viewport.top + (viewportHeight - panelHeight) / 2,
			viewport.left + (viewportWidth + panelWidth) / 2,
			viewport.top + (viewportHeight + panelHeight) / 2
		};
		fillRect(hdc, panel, RGB(12, 16, 22));
		PenHandle borderPen(CreatePen(PS_SOLID, 2, RGB(205, 162, 58)));
		if (borderPen) {
			SelectObjectScope penSelect(hdc, borderPen.get());
			SelectObjectScope nullBrushSelect(hdc, GetStockObject(NULL_BRUSH));
			Rectangle(hdc, panel.left, panel.top, panel.right, panel.bottom);
		}

		{
			SelectObjectScope titleSelect(hdc, titleFont.get());
			const std::string title = "MISSION COMPLETE";
			SIZE titleSize{};
			GetTextExtentPoint32A(hdc, title.c_str(), static_cast<int>(title.size()), &titleSize);
			drawTextLine(hdc, panel.left + (panelWidth - titleSize.cx) / 2,
				panel.top + 18, title, RGB(255, 220, 88));
		}

		SelectObjectScope bodySelect(hdc, bodyFont.get());
		auto y = panel.top + 68;
		const auto x = panel.left + 34;
		auto line = [&](const std::string& label, COLORREF color = RGB(225, 230, 235)) {
			drawTextLine(hdc, x, y, label, color);
			y += 28;
		};
		line("TIME                 " + formatCompletionTime(summary.completionSeconds));
		line("ENEMIES DEFEATED     " + std::to_string(summary.displayedEnemies)
			+ "/" + std::to_string(summary.stats.totalEnemies)
			+ "   +" + std::to_string(summary.displayedEnemies * 500));
		line("ITEMS                " + std::to_string(summary.displayedItems)
			+ "/" + std::to_string(summary.stats.totalItems)
			+ "   +" + std::to_string(summary.displayedItems * 100));
		line("PROPERTY DESTROYED   " + std::to_string(summary.displayedDestroyedProps)
			+ "/" + std::to_string(summary.stats.totalDestructibleProps)
			+ "   -" + std::to_string(summary.displayedDestroyedProps * 150),
			RGB(240, 155, 130));
		line("TIME BONUS                   +" + std::to_string(summary.timeBonus));
		line("MISSION BONUS                +5000");
		line("TOTAL SCORE                  " + std::to_string(summary.displayedScore), RGB(255, 220, 88));

		if (!summary.countingComplete) {
			return;
		}

		y += 8;
		line("TOP FIVE", RGB(140, 205, 255));
		if (summary.leaderboard.empty()) {
			line("No completed missions recorded", RGB(140, 148, 160));
		}
		else {
			for (size_t index = 0; index < summary.leaderboard.size(); ++index) {
				const auto& entry = summary.leaderboard[index];
				line(std::to_string(index + 1) + ". " + entry.name
					+ "   " + std::to_string(entry.score)
					+ "   " + formatCompletionTime(entry.completionSeconds));
			}
		}

		if (summary.enteringName) {
			line("TOP FIVE - ENTER NAME: " + summary.playerName + "_", RGB(150, 230, 150));
			line("ENTER: SAVE   ESC: USE PLAYER", RGB(150, 158, 170));
		}
		else if (summary.awaitingRestart) {
			line("START A NEW MISSION?   Y: YES   N: NO", RGB(150, 230, 150));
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
		const bool guided = !g_companion.label.empty();
		return {
			.minimap = currentMinimapView(),
			.mapProjected = mapIsProjected(),
			.life = g_playerLife,
			.arsenal = g_arsenal,
			.events = g_eventLog,
			.nowMs = GetTickCount64(),
			.keyImage = keyHudTextureForId,
			.portrait = currentPortrait(),
			.clock = g_virtualClock.text(),
			.objective = guided ? g_companion.label : g_mission.objective(g_playerKit, g_lifts),
			.guide = guided ? "Guide  |  " + guideDirection() : std::string(),
			.performance = performance
		};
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
			const int state = SaveDC(hdc);
			SetTextColor(hdc, RGB(240, 244, 249));
			SetBkColor(hdc, RGB(15, 21, 29));
			SetBkMode(hdc, OPAQUE);
			SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
			RECT hint{ videoPosX + 16, videoPosY + renderHeight - 36,
				videoPosX + renderWidth - 16, videoPosY + renderHeight };
			DrawTextA(hdc, "  Rooftop arrival  |  Enter to skip  ", -1, &hint, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
			if (state) {
				RestoreDC(hdc, state);
			}
			return;
		}

		// The HUD font never changes; create it once and reuse it. Recreating a
		// GDI font every frame (font mapping) is pure overhead on the per-frame
		// HUD path. UI is single-threaded, so a static handle is safe.
		static FontHandle font(CreateFontA(
			-13,
			0,
			0,
			0,
			FW_SEMIBOLD,
			FALSE,
			FALSE,
			FALSE,
			ANSI_CHARSET,
			OUT_DEFAULT_PRECIS,
			CLIP_DEFAULT_PRECIS,
			DEFAULT_QUALITY,
			DEFAULT_PITCH | FF_DONTCARE,
			"Consolas"));
		SelectObjectScope fontSelect(hdc, font.get());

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

		if (g_gameCompleted) {
			drawCompletionSummaryPanel(hdc, viewport);
		}
		else if (g_playerLife.gameOver || !g_playerLife.alive()) {
			GdiHudCanvas canvas(hdc);
			drawLifeMessage(canvas, toHudRect(viewport), g_playerLife);
		}

		if (g_fullscreen && GetTickCount64() < g_fullscreenHelpUntil) {
			const auto center = (viewport.left + viewport.right) / 2;
			GdiHudCanvas canvas(hdc);
			drawHudLabel(canvas, { center - 94, viewport.top + 10, center + 94, viewport.top + 38 },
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
			"LIVES " + std::to_string(g_playerLife.livesRemaining),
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

	int playerAlphaForFacingDegrees(const Player& player, double facingDegrees)
	{
		auto normalized = std::fmod(facingDegrees, 360.0);
		if (normalized < 0.0) {
			normalized += 360.0;
		}

		const auto facingRay = static_cast<int>(
			std::round(normalized * static_cast<double>(player.deg360()) / 360.0));
		return facingRay - player.degHalfVisual();
	}

	void loadWorldRules(
		const std::string& worldPath, const nlohmann::json& document)
	{
		g_lifts.load(document);
		g_mission.load(worldPath, document);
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
	g_companion = {};
	g_guideProjection.picture = {};
	g_eventLog.clear();
	if (!preservePlayerStats) {
		g_guideTips = {};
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
		MessageBox(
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

		MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	if (loadResult.version == 3 && !g_openGLRenderer) {
		MessageBoxA(g_hWnd, "Version 3 worlds require OpenGL.", g_szAppTitle, MB_OK | MB_ICONERROR);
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
		camera->setAlpha(playerAlphaForFacingDegrees(*camera, worldMap->getPlayerFacingDegrees()));
	}

	if (!preservePlayerStats) {
		g_playerLife.restart();
		g_missionElapsedSeconds = 0.0;
		g_completionSummary = {};
		g_gameCompleted = false;
		g_gameCompletedMessageShown = false;
		g_savePoints.reset();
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
				MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
			}
		}, *worldMap);

		for (const auto& instance : scene->spriteInstances) {
			const auto spriteIndex = g_combat.spawn(
				instance, looks, *worldMap, sceneSprites, CELL_SIZE, worldPath, g_activeLayerId);
			if (!spriteIndex || instance.name != "mission_guide" || instance.spriteSet != "guide_robot"
				|| isActorInstance(instance)) {
				continue;
			}

			auto& guide = *sceneSprites.get(*spriteIndex);
			g_companion.index = *spriteIndex;
			guide.visible = false; // The crew disembarks after the landing sequence.
			if (playerStartOverride) {
				guide.x = playerStartOverride->xCell * CELL_SIZE;
				guide.y = playerStartOverride->yCell * CELL_SIZE;
			}
			guide.followsGround = true;
			guide.solidBody = true;
			if (guide.collisionRadius <= 0) guide.collisionRadius = guide.scale * 0.43;
		}

		reportLoading(0.92, "Loading weapons");
		g_arsenal.load(*scene, {
			.directory = projectDir,
			.loadTexture = loadTextureFromFile,
			.reportError = [](const std::string& message) {
				MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONWARNING);
			}
		});
	}

	theWorldMap = std::move(worldMap);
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
	g_footstepDistance = kInitialFootstepDistance;
	g_footstepVariant = 0;
	g_bundledFootstepDir = directoryOf(findBundledDemoFile("effects/footsteps/step-stone-1.ogg"));

	return true;
}

static
bool LoadDefaultWorldIntoEngine()
{
	if (g_openGLRenderer) {
		if (const auto path = findBundledDemoFile("coastal.world.json"); !path.empty()) {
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
		g_landingIntro->audioStop.request_stop();
		g_landingIntro.reset();
	}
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
		MessageBoxA(g_hWnd, ("Cannot read project JSON: " + projectPath).c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}
	auto sceneResult = sceneLoader.loadFromDocument(
		assets.project, loadingDifferentProject ? std::string{} : g_activeLayerId);
	if (!sceneResult.success) {
		std::string message = "Failed to load project file:\n" + projectPath;
		for (const auto& error : sceneResult.errors) {
			message += "\n";
			message += error;
		}

		MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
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
			MessageBoxA(g_hWnd, ("Cannot read world JSON: " + worldPath).c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
			return false;
		}
	}
	const auto& worldDocument = assets.world();
	if (!g_openGLRenderer && worldDocument.contains("version") && worldDocument["version"] == 3) {
		MessageBoxA(g_hWnd, "Version 3 worlds require OpenGL. Select OpenGL and open the world again.",
			g_szAppTitle, MB_OK | MB_ICONERROR);
		return false;
	}

	if (loadingDifferentProject) {
		g_activeLayerId.clear();
		g_combat.ledger = {};
		g_playerKit.keys.clear();
		g_autoCheckpoint = {};
		g_playerLife.revive();
		g_gameCompleted = false;
		g_gameCompletedMessageShown = false;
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

			MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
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

	if (loadingDifferentProject) {
		g_virtualClock.reset();
		g_sceneLighting.solarMinute = g_virtualClock.minuteOfDay();
	}
	cancelLandingIntro();
	if (loadingDifferentProject && g_openGLRenderer) {
		const auto asset = readJsonString(worldDocument, "landingIntroModel", {});
		const auto& models = theWorldMap->getModels();
		const auto model = std::find_if(models.begin(), models.end(), [&](const auto& entry) {
			return !asset.empty() && entry.mesh->assetName == asset;
		});
		if (model != models.end()) {
			g_landingIntro = LandingIntro{ *g_player, static_cast<std::size_t>(model - models.begin()) };
			auto& intro = *g_landingIntro;
			intro.dropshipAudio = asset == kDropshipAsset;
			intro.camera.setCenterProj(1.05);
			const auto config = worldDocument.find("landingIntroRamp");
			if (config != worldDocument.end() && config->is_object()) {
				const auto rampName = readJsonString(*config, "asset", {});
				const auto ramp = std::find_if(models.begin(), models.end(), [&](const auto& entry) {
					return !rampName.empty() && entry.mesh->assetName == rampName;
				});
				const auto hinge = config->find("hinge");
				if (ramp != models.end() && ramp != model && hinge != config->end() && hinge->is_object()) {
					const auto height = readJsonDouble(*hinge, "heightFraction", -1.0);
					const auto forward = readJsonDouble(*hinge, "forwardFraction", 0.0);
					const auto degrees = readJsonDouble(*hinge, "closedDegrees", 0.0);
					if (height >= 0.0 && height <= 1.0 && std::isfinite(forward) && degrees > 0.0 && degrees <= 180.0) {
						const auto yaw = std::remainder(ramp->yawDegrees, 360.0) * std::numbers::pi / 180.0;
						const auto distance = forward * ramp->height;
						const auto ground = theWorldMap->modelBaseHeight(*ramp);
						intro.ramp = LandingRamp{ static_cast<std::size_t>(ramp - models.begin()), {
							static_cast<float>(ramp->x - std::sin(yaw) * distance),
							static_cast<float>(ground + height * ramp->height),
							static_cast<float>(ramp->y + std::cos(yaw) * distance) },
							static_cast<float>(std::cos(yaw)), static_cast<float>(std::sin(yaw)),
							static_cast<float>(degrees * std::numbers::pi / 180.0) };
					}
				}
				if (const auto camera = config->find("camera"); camera != config->end() && camera->is_object()) {
					const auto start = readPlayerStart(*camera, {});
					if (start.xCell >= 0.0 && start.xCell < theWorldMap->getColCount()
						&& start.yCell >= 0.0 && start.yCell < theWorldMap->getRowCount()) {
						intro.camera.setPos({ start.xCell * theWorldMap->getCellDx(), start.yCell * theWorldMap->getCellDy() });
						intro.camera.setAlpha(playerAlphaForFacingDegrees(intro.camera, start.facingDegrees));
					}
				}
			}
		}
	}

	g_projectAssets = std::move(assets);
	g_currentProjectPath = projectPath;
	g_currentWorldPath = worldPath;
	g_currentWorldDir = worldDir;
	g_currentProjectDir = projectDir;
	saveAutoCheckpoint(false);
	configureDeveloperMenus();

	return true;
}

static void finishLandingIntro()
{
	const bool disembark = g_landingIntro->ramp.has_value();
	cancelLandingIntro();
	if (disembark) {
		pushEventMessage("Use the rear ramp to reach the rooftop.");
	}
}

static void updateLandingIntro(double deltaSeconds)
{
	auto& intro = *g_landingIntro;
	const auto previous = intro.elapsed;
	intro.elapsed += deltaSeconds;
	if (intro.dropshipAudio) {
		const auto stop = intro.audioStop.get_token();
		if (previous == 0.0) {
			playWorldSoundEffect("effects/dropship/engine-descent.wav", 68, stop);
		}
		if (previous < kLandingDescentSeconds && intro.elapsed >= kLandingDescentSeconds) {
			playWorldSoundEffect("effects/dropship/touchdown.ogg", 83, stop);
		}
		if (intro.ramp && previous < kRampOpeningStart && intro.elapsed >= kRampOpeningStart) {
			playWorldSoundEffect("effects/dropship/hatch-opening.ogg", 67, stop);
		}
	}
	const auto duration = intro.ramp ? kRampIntroSeconds : 6.5;
	if (intro.elapsed >= duration) {
		finishLandingIntro();
	}
}

static
bool LoadProjectOrWorldIntoEngine(const std::string& path)
{
	return LoadProjectIntoEngine(path);
}

static
void RestartGameFromBeginning()
{
	if (g_currentProjectPath.empty()) {
		return;
	}

	const auto projectPath = g_currentProjectPath;
	g_currentProjectPath.clear();
	g_playerLife.gameOver = false;
	g_playerLife.livesRemaining = PlayerLife::initialLives;
	g_autoCheckpoint = {};
	LoadProjectIntoEngine(projectPath);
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
	openFile.lpstrTitle = "Open nuRCADE Project or World";

	if (!GetOpenFileName(&openFile)) {
		return false;
	}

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
		g_landingIntro->audioStop.request_stop();
		g_landingIntro->audioStop = std::stop_source{};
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
	if (!g_developerMode) {
		return;
	}

	static constexpr const char* kAllKeyIds[] = {
		"green",
		"blue",
		"red",
		"yellow"
	};

	auto changed = false;
	for (const auto* keyId : kAllKeyIds) {
		changed = g_playerKit.addKey(keyId) || changed;
	}
	syncWorldDoorKeyring();

	pushEventMessage(changed ? "All keys enabled" : "All keys already enabled");
}

static
void GivePlayerAllWeapons()
{
	if (!g_developerMode) {
		return;
	}

	pushEventMessage(g_arsenal.unlockAll()
		? "All weapons available"
		: "All weapons already available");
}

static
void RefillPlayerAmmo()
{
	if (!g_developerMode) {
		return;
	}

	switch (g_arsenal.refillAll()) {
	case Arsenal::Refill::NoAmmoWeapon:
		pushEventMessage("No ammo-based weapon available");
		break;
	case Arsenal::Refill::Full:
		pushEventMessage("Ammo already full");
		break;
	case Arsenal::Refill::Refilled:
		pushEventMessage("Ammo refilled");
		break;
	}
}

static
void RefillPlayerEnergy()
{
	if (!g_developerMode) {
		return;
	}

	const auto previousHealth = g_playerLife.stats.health;
	g_playerLife.stats.health = maxDouble(
		0.0,
		g_playerLife.stats.maxHealth);

	pushEventMessage(
		g_playerLife.stats.health > previousHealth + 0.5
		? "Energy restored"
		: "Energy already full");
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
	const auto options = parseCommandLineOptions(lpCmdLine);
	if (!options.rendererError.empty()) {
		MessageBoxA(nullptr, options.rendererError.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
		return 1;
	}
	g_developerMode = options.developerMode;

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
			MessageBoxA(g_hWnd, error.what(), "nuRCADE OpenGL startup failed", MB_OK | MB_ICONERROR);
			DestroyWindow(g_hWnd);
			return 1;
		}
	}

	g_backgroundMusicEnabled = options.backgroundMusicEnabled;
	g_soundEffectsEnabled = options.soundEffectsEnabled;
	g_playerLife.immortal = g_developerMode && options.playerImmortal;
	configureDeveloperMenus();
	updateBackgroundMusicMenu();

	const auto loaded = options.projectPath.empty()
		? LoadDefaultWorldIntoEngine()
		: LoadProjectOrWorldIntoEngine(options.projectPath);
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
			for (int step = 0; step < steps && !g_resetSimulationClock; ++step) {
				g_virtualClock.advance(SimulationClock::stepSeconds);
				if (g_landingIntro) {
					updateLandingIntro(SimulationClock::stepSeconds);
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
				MessageBoxA(g_hWnd, error.what(), "nuRCADE renderer failed", MB_OK | MB_ICONERROR);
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

		MessageBox(g_hWnd, message.c_str(), g_szAppTitle, MB_OK | MB_ICONERROR);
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

	// Give the guide time to clear the threshold even on immediate floor selection.
	const auto* robot = g_companion.lift ? g_sceneSprites.get(g_companion.index) : nullptr;
	const auto guideBoarding = robot && robot->visible
		&& !g_companion.lift->readyToDepart({ robot->x, robot->y });
	const auto update = g_lifts.update(g_activeLayerId, *g_player, *theWorldMap, deltaSeconds, guideBoarding);
	if (update.panelOpened) {
		pushEventMessage("Choose destination");
	}
	if (!update.arrival) {
		return;
	}

	const auto& arrival = *update.arrival;
	const auto* start = arrival.hasTargetPlayerStart ? &arrival.targetPlayerStart : nullptr;
	const auto cabinSide = g_companion.cabinSide;
	g_activeLayerId = arrival.toLayer;
	if (!SwitchToActiveLayer(start, true)) {
		return;
	}
	g_lifts.arrive(arrival, *theWorldMap);
	if (start != nullptr) {
		g_companion.cabinSide = cabinSide;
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

static
void UpdateActors(double deltaSeconds)
{
	if (!g_player || !theWorldMap) {
		return;
	}

	auto actorPositions = g_combat.actorPositions(g_sceneSprites);
	if (const auto* robot = g_sceneSprites.get(g_companion.index); robot && robot->visible) {
		actorPositions.emplace_back(robot->x, robot->y);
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
	updateSavePointInteraction();
	g_sceneSprites.setPlayerBody(g_player->getPosition(),
		maxDouble(4.0, (std::min)(theWorldMap->getCellDx(), theWorldMap->getCellDy()) / 8.0));
	updatePlayerPickups();
	if (g_playerLife.alive()) updateCompanion(deltaSeconds);
	updateGuideProjection(deltaSeconds);
	updatePlayerLifeState(deltaSeconds);
	g_playerLife.updateDamageFlash(deltaSeconds);
	if (g_playerLife.alive()
		&& !g_gameCompleted
		&& !g_playerLife.gameOver) {
		g_missionElapsedSeconds += deltaSeconds;
	}

	if (g_playerLife.alive() && !g_gameCompleted) {
		g_combat.update(currentActorScene(), deltaSeconds);
	}
	g_combat.advanceAnimations(g_sceneSprites, deltaSeconds);
	if (g_arsenal.advance(deltaSeconds, g_playerMovingThisFrame)) {
		announceWeaponReload();
	}
	updateGameCompletionState();
	updateCompletionSummary(deltaSeconds);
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

	if (pollKey(VK_PRIOR)) {
		g_player->setSlope(
			g_player->getSlope() + KEYBSTEP);
	}
	else if (pollKey(VK_NEXT)) {
		g_player->setSlope(
			g_player->getSlope() - KEYBSTEP);
	}

	if (pollKey(VK_END)) {
		g_player->setCenterProj(double(0.90));
	}
	else if (pollKey(VK_HOME)) {
		g_player->setCenterProj(double(0.10));
	}

	Arsenal::Controls controls{ .fire = pollKey(VK_SPACE), .reload = pollKey('R') };
	for (size_t index = 0; index < controls.select.size(); ++index) {
		controls.select[index] = pollKey('1' + static_cast<int>(index));
	}
	const auto action = g_arsenal.operate(controls);
	if (action.fired) {
		const auto& weapon = *g_arsenal.active();
		if (action.fireSound) {
			playViewWeaponFireSound(weapon);
		}
		g_combat.alertActors(currentActorScene(), weapon);
		g_combat.firePlayerWeapon(currentActorScene(), weapon);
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
			MessageBoxA(g_hWnd, error.what(), "nuRCADE renderer switch failed", MB_OK | MB_ICONERROR);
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

		std::array<ModelPose, 2> poses{};
		std::size_t poseCount = 0;
		if (g_landingIntro) {
			auto& intro = *g_landingIntro;
			const auto eased = [](double fraction) {
				const auto t = std::clamp(fraction, 0.0, 1.0);
				return t * t * (3.0 - 2.0 * t);
			};
			const auto remaining = 1.0 - eased(intro.elapsed / kLandingDescentSeconds);
			const auto lift = static_cast<float>(2.0 * theWorldMap->getCellDy() * remaining);
			intro.camera.setSlope(static_cast<int>(std::lround(0.52 * remaining * intro.camera.getYProjRes())));
			if (lift > 0.0f) {
				poses[poseCount] = ModelPose{ intro.modelIndex };
				poses[poseCount++].transform[13] = lift;
			}
			if (intro.ramp && intro.elapsed < kRampOpeningStart + kRampOpeningSeconds) {
				const auto open = eased((intro.elapsed - kRampOpeningStart) / kRampOpeningSeconds);
				const auto angle = static_cast<float>((1.0 - open) * intro.ramp->closedAngle);
				poses[poseCount++] = intro.ramp->pose(angle, lift);
			}
		}
		const RenderSceneView scene{
			g_landingIntro ? g_landingIntro->camera : *g_player,
			*theWorldMap,
			g_sceneSprites.all(),
			g_landingIntro ? nullptr : g_arsenal.active(),
			std::span(poses).first(poseCount),
			!g_landingIntro && g_guideProjection.picture.image ? &g_guideProjection.picture : nullptr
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
			MessageBox(hWnd, info, g_szAppTitle, 0);
		}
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
		if (MessageBoxA(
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
		if (g_lifts.panel().visible) {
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
		if (g_completionSummary.enteringName) {
			const auto character = static_cast<unsigned int>(wParam);
			if (character == '\r') {
				submitCompletionLeaderboardName();
			}
			else if (character == '\b') {
				if (!g_completionSummary.playerName.empty()) {
					g_completionSummary.playerName.pop_back();
				}
			}
			else if (character >= 32 && character <= 126
				&& g_completionSummary.playerName.size() < 16) {
				g_completionSummary.playerName.push_back(
					static_cast<char>(character));
			}
			return 0L;
		}
		break;

	case WM_KEYDOWN:
		// Handle any non-accelerated key commands
		// Esc belongs to the topmost overlay first; it leaves fullscreen only when no overlay is open.
		if (wParam == VK_ESCAPE && g_escapeConsumedByOverlay) {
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
		if (g_completionSummary.enteringName && wParam == VK_ESCAPE) {
			g_escapeConsumedByOverlay = true;
			g_completionSummary.playerName = "PLAYER";
			submitCompletionLeaderboardName();
			return 0L;
		}

		if (g_completionSummary.awaitingRestart) {
			if (wParam == 'Y') {
				RestartGameFromBeginning();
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
			if ((HIWORD(lParam) & KF_REPEAT) == 0 && !g_completionSummary.enteringName) {
				toggleGuideProjection();
			}
			return 0L;

		case VK_F4:
			if (g_openGLRenderer && theWorldMap && theWorldMap->solarSkyMask()
				&& (HIWORD(lParam) & KF_REPEAT) == 0) {
				// Jump the game clock to the next of morning, noon and sunset; time keeps running from there.
				constexpr std::array hours{ 8.0, 12.0, 18.0 };
				constexpr std::array labels{ "Morning (08:00)", "Noon (12:00)", "Sunset (18:00)" };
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
		SetDlgItemTextA(hDlg, IDC_ABOUT_TEXT, kAboutText);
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
	MessageBox(hWnd, szBuff, g_szAppTitle, MB_OK);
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

