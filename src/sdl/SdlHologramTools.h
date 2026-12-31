// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "Recording.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

struct SDL_Renderer;
struct SDL_Surface;
class SdlHudCanvas;

// Paints the pages of a recording in memory, with the fonts of the HUD.
class SdlHologramTools final : public HologramTools {
public:
    using Loader = std::function<std::shared_ptr<Texture>(const std::string& file)>; // Null for files that do not exist.

    SdlHologramTools(std::string worldDirectory, Loader load);
    ~SdlHologramTools() override;

    void draw(Texture& image, const std::function<void(HudCanvas&)>& paint) override;
    const Texture* picture(const std::string& file) override;

private:
    struct Destroy {
        void operator()(SDL_Renderer* renderer) const noexcept;
        void operator()(SDL_Surface* surface) const noexcept;
    };

    std::string m_directory;
    Loader m_load;
    std::map<std::string, std::shared_ptr<Texture>> m_pictures;
    std::unique_ptr<SDL_Surface, Destroy> m_surface;
    std::unique_ptr<SDL_Renderer, Destroy> m_renderer;
    std::unique_ptr<SdlHudCanvas> m_canvas; // Goes away before its renderer.
};
