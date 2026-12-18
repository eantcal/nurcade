// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "TextureLoader.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_BMP
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include <stb_image.h>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>

#include <cstddef>
#include <cstdint>
#include <utility>

std::shared_ptr<Texture> loadTextureFromFile(const std::string& path, int width, int height)
{
    int sourceWidth = 0;
    int sourceHeight = 0;
    int channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> source(
        stbi_load(path.c_str(), &sourceWidth, &sourceHeight, &channels, STBI_rgb_alpha), &stbi_image_free);
    if (!source) {
        return {};
    }

    const auto targetWidth = width > 0 ? width : sourceWidth;
    const auto targetHeight = height > 0 ? height : sourceHeight;
    auto texture = std::make_shared<Texture>(targetWidth, targetHeight);
    texture->setHasAlpha(path.ends_with(".png") || path.ends_with(".PNG"));
    auto* target = reinterpret_cast<std::uint8_t*>(texture->pixels());
    // The four channels are filtered separately, like the Windows loader does.
    if (!stbir_resize(source.get(), sourceWidth, sourceHeight, 0, target, targetWidth, targetHeight, 0,
            STBIR_4CHANNEL, STBIR_TYPE_UINT8, STBIR_EDGE_CLAMP, STBIR_FILTER_TRIANGLE)) {
        return {};
    }
    const auto count = static_cast<std::size_t>(targetWidth) * targetHeight;
    for (std::size_t index = 0; index < count; ++index) {
        std::swap(target[index * 4], target[index * 4 + 2]); // Textures store BGRA.
    }
    return texture;
}
