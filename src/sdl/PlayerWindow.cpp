// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "PlayerWindow.h"

#include "Game.h"
#include "MissionPanel.h"
#include "PauseMenu.h"
#include "CampaignMap.h"
#include "TitleScreen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {

SDL_FRect sdlRect(const HudRect& area)
{
    return { static_cast<float>(area.left), static_cast<float>(area.top),
        static_cast<float>(area.width()), static_cast<float>(area.height()) };
}

} // namespace

void checkSdl(bool succeeded, const char* action)
{
    if (!succeeded) {
        throw std::runtime_error(std::string(action) + ": " + SDL_GetError());
    }
}

GameView::GameView(SDL_Renderer* renderer)
    : m_renderer(renderer)
    , m_canvas(renderer)
{
}

void GameView::compose(const FrameBuffer& frame, const HudRect& area, Game& game,
    const VirtualClock& clock, const std::string& performance)
{
    const auto width = static_cast<int>(frame.width());
    const auto height = static_cast<int>(frame.height());
    if (!m_frame || m_frame->w != width || m_frame->h != height) {
        m_frame.reset(SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_XRGB8888,
            SDL_TEXTUREACCESS_STREAMING, width, height));
        checkSdl(m_frame != nullptr, "Could not create the frame texture");
    }
    checkSdl(SDL_UpdateTexture(m_frame.get(), nullptr, frame.data(), static_cast<int>(frame.pitchBytes())),
        "Could not upload the frame");
    const auto target = sdlRect(area);
    checkSdl(SDL_RenderTexture(m_renderer, m_frame.get(), nullptr, &target), "Could not show the frame");
    const auto& life = game.life();
    tint(area, { 255, 0, 0 }, life.damageFlashOpacity());
    tint(area, { 170, 0, 0 }, life.deathOverlayOpacity());

    m_liftButtons.clear();
    if (game.landing()) {
        const auto veil = game.intro().veil();
        tint(area, veil.color, veil.opacity);
        if (const auto* line = game.landingLine()) {
            drawSubtitle(m_canvas, area, line->speaker, line->text);
        }
        const auto middle = (area.left + area.right) / 2;
        const bool saved = std::filesystem::exists(savedGameFile());
        const auto text = std::string(game.intro().title()) + "  |  Enter to skip"
            + (saved ? "  |  P, then L: load the saved game" : "");
        const auto half = std::min(area.width(), m_canvas.textWidth(text, HudFont::Small) + 16) / 2;
        drawHudLabel(m_canvas, { middle - half, area.bottom - 40, middle + half, area.bottom - 12 }, text, hudRgb(240, 244, 249));
        return;
    }
    if (game.briefing()) {
        drawBriefing(m_canvas, area, game.mission().plan());
        return;
    }
    if (const auto* summary = game.summary()) {
        summary->draw(m_canvas, area);
        return;
    }
    if (life.alive() && !life.gameOver) {
        drawHud(m_canvas, area, game.hud(clock.text(), performance));
    }
    if (game.missionStatusOpen() && life.alive()) {
        drawMissionStatus(m_canvas, area, game.mission().plan(), game.missionStats());
    }
    drawLifeMessage(m_canvas, area, life);
    m_liftButtons = drawLiftPanel(m_canvas, area, game.lifts(), game.kit(), game.currentLayer());
    if (game.savePointOpen()) {
        drawSavePointPanel(m_canvas, area);
    }
}

std::optional<std::size_t> GameView::floorAt(HudPoint point) const
{
    for (const auto& [button, floor] : m_liftButtons) {
        if (button.contains(point)) {
            return floor;
        }
    }
    return std::nullopt;
}

void GameView::tint(const HudRect& area, std::array<Uint8, 3> color, double opacity)
{
    if (opacity > 0.0) {
        const auto target = sdlRect(area);
        SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(m_renderer, color[0], color[1], color[2], static_cast<Uint8>(std::lround(opacity * 255.0)));
        SDL_RenderFillRect(m_renderer, &target);
    }
}

PlayerWindow::PlayerWindow(int width, int height, bool fullscreen, const std::string& gameTitle)
    : m_hasMenus(gameTitle.empty())
    , m_width(width)
    , m_height(height)
{
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    checkSdl(SDL_CreateWindowAndRenderer(m_hasMenus ? "nuRCADE Player" : gameTitle.c_str(), width,
        height + (m_hasMenus ? MenuBar::height : 0),
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0),
        &window, &renderer), "Could not open the player window");
    m_window.reset(window);
    m_renderer.reset(renderer);
    SDL_SetRenderVSync(renderer, 1);
    m_view.emplace(renderer);
}

SDL_Point PlayerWindow::sizeAt(double scale) const
{
    // The menu bar is measured in pixels, the window may not be.
    const auto density = std::max(0.1f, SDL_GetWindowPixelDensity(handle()));
    return { static_cast<int>(std::lround(m_width * scale)),
        static_cast<int>(std::lround(m_height * scale + (m_hasMenus ? MenuBar::height / density : 0.0f))) };
}

bool PlayerWindow::hasScale(double scale) const
{
    const auto expected = sizeAt(scale);
    SDL_Point size{};
    SDL_GetWindowSize(handle(), &size.x, &size.y);
    return !fullscreen() && !maximized() && std::abs(size.x - expected.x) <= 1 && std::abs(size.y - expected.y) <= 1;
}

void PlayerWindow::setScale(double scale)
{
    if (maximized()) {
        SDL_RestoreWindow(handle());
    }
    const auto size = sizeAt(scale);
    SDL_SetWindowSize(handle(), size.x, size.y);
}

HudRect PlayerWindow::gameArea() const
{
    HudRect area;
    checkSdl(SDL_GetWindowSizeInPixels(handle(), &area.right, &area.bottom), "Could not read the window size");
    if (m_hasMenus && !fullscreen()) {
        area.top = MenuBar::height;
    }
    return has(SDL_WINDOW_MINIMIZED) || area.width() <= 0 || area.height() <= 0 ? HudRect{} : area;
}

void PlayerWindow::show(const FrameBuffer& frame, Game& game, const VirtualClock& clock, const std::string& performance,
    const PauseMenu& pause)
{
    const auto area = gameArea();
    m_view->compose(frame, area, game, clock, performance);
    pause.draw(m_view->canvas(), area);
    if (menusVisible()) {
        m_menus.draw(m_view->canvas(), { 0, 0, area.right, area.bottom });
    }
    checkSdl(SDL_RenderPresent(m_renderer.get()), "Could not show the frame");
}

void PlayerWindow::showTitle(TitleScreen& title, bool music, bool effects)
{
    SDL_SetRenderDrawColor(m_renderer.get(), 0, 0, 0, 255);
    SDL_RenderClear(m_renderer.get());
    title.draw(m_view->canvas(), gameArea(), { fullscreen(), music, effects });
    checkSdl(SDL_RenderPresent(m_renderer.get()), "Could not show the title screen");
}

void PlayerWindow::showMap(const CampaignMap& map)
{
    SDL_SetRenderDrawColor(m_renderer.get(), 0, 0, 0, 255);
    SDL_RenderClear(m_renderer.get());
    map.draw(m_view->canvas(), gameArea());
    checkSdl(SDL_RenderPresent(m_renderer.get()), "Could not show the map");
}

void PlayerWindow::showLoading(const std::string& name)
{
    const auto area = gameArea();
    SDL_SetRenderDrawColor(m_renderer.get(), 0, 0, 0, 255);
    SDL_RenderClear(m_renderer.get());
    auto& canvas = m_view->canvas();
    const auto text = "Loading " + name + "...";
    canvas.text((area.left + area.right - canvas.textWidth(text, HudFont::Large)) / 2,
        (area.top + area.bottom) / 2 - 10, text, hudRgb(236, 238, 242), HudFont::Large);
    SDL_RenderPresent(m_renderer.get());
}

void PlayerWindow::forgetImages()
{
    m_view.emplace(m_renderer.get());
}

HudPoint PlayerWindow::pointOf(SDL_Event mouse) const
{
    SDL_ConvertEventToRenderCoordinates(m_renderer.get(), &mouse);
    const bool moving = mouse.type == SDL_EVENT_MOUSE_MOTION;
    return { static_cast<int>(moving ? mouse.motion.x : mouse.button.x),
        static_cast<int>(moving ? mouse.motion.y : mouse.button.y) };
}

void PlayerWindow::tell(const std::string& title, const std::string& text, bool error) const
{
    if (!SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION,
            translated(title).c_str(), translated(text).c_str(), handle())) {
        (error ? std::cerr : std::cout) << translated(title) << '\n' << translated(text) << std::endl;
    }
}

bool PlayerWindow::confirmExit() const
{
    const auto keep = translated("Keep playing");
    const auto leave = translated("Exit");
    const auto title = translated("Confirm exit");
    const auto text = translated("Exit the game?\nUnsaved progress will be lost.");
    const SDL_MessageBoxButtonData buttons[]{
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, keep.c_str() },
        { 0, 1, leave.c_str() }
    };
    const SDL_MessageBoxData question{ SDL_MESSAGEBOX_INFORMATION, handle(), title.c_str(),
        text.c_str(), 2, buttons, nullptr };
    int choice = 0;
    return !SDL_ShowMessageBox(&question, &choice) || choice == 1;
}
