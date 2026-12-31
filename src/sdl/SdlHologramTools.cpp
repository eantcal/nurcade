// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#include "SdlHologramTools.h"

#include "AssetPath.h"
#include "SdlHudCanvas.h"

#include <cstring>
#include <utility>

void SdlHologramTools::Destroy::operator()(SDL_Renderer* renderer) const noexcept
{
    SDL_DestroyRenderer(renderer);
}

void SdlHologramTools::Destroy::operator()(SDL_Surface* surface) const noexcept
{
    SDL_DestroySurface(surface);
}

SdlHologramTools::SdlHologramTools(std::string worldDirectory, Loader load)
    : m_directory(std::move(worldDirectory))
    , m_load(std::move(load))
{
}

SdlHologramTools::~SdlHologramTools() = default;

void SdlHologramTools::draw(Texture& image, const std::function<void(HudCanvas&)>& paint)
{
    const auto width = static_cast<int>(image.width()), height = static_cast<int>(image.height());
    if (!m_surface || m_surface->w != width || m_surface->h != height) {
        m_canvas.reset();
        m_renderer.reset();
        m_surface.reset(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888));
        m_renderer.reset(m_surface ? SDL_CreateSoftwareRenderer(m_surface.get()) : nullptr);
        if (m_renderer) {
            m_canvas = std::make_unique<SdlHudCanvas>(m_renderer.get());
        }
    }
    if (!m_canvas) {
        return;
    }
    SDL_SetRenderDrawColor(m_renderer.get(), 0, 0, 0, 255);
    SDL_RenderClear(m_renderer.get());
    paint(*m_canvas);
    SDL_FlushRenderer(m_renderer.get());
    for (int y = 0; y < height; ++y) {
        std::memcpy(image.pixels() + static_cast<std::size_t>(y) * width,
            static_cast<const char*>(m_surface->pixels) + static_cast<std::size_t>(y) * m_surface->pitch, static_cast<std::size_t>(width) * 4);
    }
}

const Texture* SdlHologramTools::picture(const std::string& file)
{
    const auto found = m_pictures.find(file);
    return (found != m_pictures.end() ? found : m_pictures.emplace(file, m_load(joinPath(m_directory, file))).first)->second.get();
}
