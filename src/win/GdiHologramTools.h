// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "Recording.h"

#include <windows.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

// Paints the pages of a recording in memory, with the fonts of the HUD.
class GdiHologramTools final : public HologramTools {
public:
    using Loader = std::function<std::shared_ptr<Texture>(const std::string& file)>; // Takes the path in the world. Null when there is none.

    explicit GdiHologramTools(Loader load);
    GdiHologramTools(const GdiHologramTools&) = delete;
    GdiHologramTools& operator=(const GdiHologramTools&) = delete;
    ~GdiHologramTools() override;

    void forgetPictures() noexcept { m_pictures.clear(); } // For another world.
    void draw(Texture& image, const std::function<void(HudCanvas&)>& paint) override;
    const Texture* picture(const std::string& file) override;

private:
    void release() noexcept;

    Loader m_load;
    std::map<std::string, std::shared_ptr<Texture>> m_pictures;
    HDC m_dc = nullptr;
    HBITMAP m_bitmap = nullptr;
    HGDIOBJ m_previous = nullptr;
    void* m_pixels = nullptr;
    int m_width = 0;
    int m_height = 0;
};
