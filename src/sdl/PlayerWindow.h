// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "FrameBuffer.h"
#include "Hud.h"
#include "MenuBar.h"
#include "SdlHudCanvas.h"
#include "VirtualClock.h"

#include <array>
#include <SDL3/SDL.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

class Game;
class CampaignMap;
class PauseMenu;
class TitleScreen;

// Throws with the error of SDL when an operation fails.
void checkSdl(bool succeeded, const char* action);

// Composes finished frames: the 3D view, the tints and the HUD.
class GameView {
public:
    explicit GameView(SDL_Renderer* renderer);

    // Stretches the frame over the area.
    void compose(const FrameBuffer& frame, const HudRect& area, Game& game,
        const VirtualClock& clock, const std::string& performance = {});

    // The floor whose button is at this point of the last frame.
    std::optional<std::size_t> floorAt(HudPoint point) const;

    SdlHudCanvas& canvas() noexcept { return m_canvas; }

private:
    void tint(const HudRect& area, std::array<Uint8, 3> color, double opacity);

    SDL_Renderer* m_renderer;
    SdlHudCanvas m_canvas;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> m_frame{ nullptr, &SDL_DestroyTexture };
    LiftButtons m_liftButtons;
};

// The visible window with its menu bar.
class PlayerWindow {
public:
    // The size is that of the game, below the menu bar.
    // A finished game has a title and no menu bar.
    PlayerWindow(int width, int height, bool fullscreen, const std::string& gameTitle = {});

    SDL_Window* handle() const noexcept { return m_window.get(); }

    bool fullscreen() const noexcept { return has(SDL_WINDOW_FULLSCREEN); }
    void toggleFullscreen() { SDL_SetWindowFullscreen(handle(), !fullscreen()); }
    bool maximized() const noexcept { return has(SDL_WINDOW_MAXIMIZED); }
    void maximize() { SDL_MaximizeWindow(handle()); }
    // Relative to the size given at the start.
    bool hasScale(double scale) const;
    void setScale(double scale);

    // Where the game goes, in pixels. Empty while the window is minimized.
    HudRect gameArea() const;
    void show(const FrameBuffer& frame, Game& game, const VirtualClock& clock, const std::string& performance,
        const PauseMenu& pause);
    void showTitle(TitleScreen& title, bool music, bool effects);
    void showMap(const CampaignMap& map);
    void showLoading(const std::string& name);
    void forgetImages(); // Call it before the images of a world are released.

    // A fullscreen window shows its menu bar only while a menu is open.
    MenuBar& menus() noexcept { return m_menus; }
    bool hasMenus() const noexcept { return m_hasMenus; }
    bool menusVisible() const noexcept { return m_hasMenus && (!fullscreen() || m_menus.isOpen()); }

    HudPoint pointOf(SDL_Event mouse) const; // In pixels.
    std::optional<std::size_t> floorAt(HudPoint point) const { return m_view->floorAt(point); }

    void tell(const std::string& title, const std::string& text, bool error = false) const;
    bool confirmExit() const;

private:
    bool has(SDL_WindowFlags flag) const noexcept { return (SDL_GetWindowFlags(handle()) & flag) != 0; }
    SDL_Point sizeAt(double scale) const;

    const bool m_hasMenus;
    int m_width;
    int m_height;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> m_window{ nullptr, &SDL_DestroyWindow };
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> m_renderer{ nullptr, &SDL_DestroyRenderer };
    std::optional<GameView> m_view;
    MenuBar m_menus;
};
