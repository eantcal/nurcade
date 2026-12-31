// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#include "GdiHologramTools.h"

#include "GdiHudCanvas.h"

#include <cstring>
#include <utility>

GdiHologramTools::GdiHologramTools(Loader load)
    : m_load(std::move(load))
{
}

GdiHologramTools::~GdiHologramTools()
{
    release();
}

void GdiHologramTools::release() noexcept
{
    if (m_dc && m_previous) SelectObject(m_dc, m_previous);
    if (m_bitmap) DeleteObject(m_bitmap);
    if (m_dc) DeleteDC(m_dc);
    m_dc = nullptr;
    m_bitmap = nullptr;
    m_previous = nullptr;
    m_pixels = nullptr;
}

void GdiHologramTools::draw(Texture& image, const std::function<void(HudCanvas&)>& paint)
{
    const auto width = static_cast<int>(image.width()), height = static_cast<int>(image.height());
    if (!m_pixels || m_width != width || m_height != height) {
        release();
        m_width = width;
        m_height = height;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof info.bmiHeader;
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height; // The first line is at the top.
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        m_dc = CreateCompatibleDC(nullptr);
        m_bitmap = CreateDIBSection(m_dc, &info, DIB_RGB_COLORS, &m_pixels, nullptr, 0);
        if (!m_dc || !m_bitmap) {
            release();
            return;
        }
        m_previous = SelectObject(m_dc, m_bitmap);
    }
    const auto bytes = static_cast<std::size_t>(width) * height * 4;
    std::memset(m_pixels, 0, bytes);
    {
        GdiHudCanvas canvas(m_dc);
        paint(canvas);
    }
    GdiFlush();
    std::memcpy(image.pixels(), m_pixels, bytes);
}

const Texture* GdiHologramTools::picture(const std::string& file)
{
    const auto found = m_pictures.find(file);
    return (found != m_pictures.end() ? found : m_pictures.emplace(file, m_load(file)).first)->second.get();
}
