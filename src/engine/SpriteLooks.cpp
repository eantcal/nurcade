// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SpriteLooks.h"

#include "SpriteMetadataLoader.h"
#include "WorldMap.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace {

std::string directoryOf(const std::string& path)
{
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

std::string joinPath(const std::string& base, const std::string& relative)
{
    const bool absolute = (relative.size() > 1 && relative[1] == ':')
        || (!relative.empty() && (relative[0] == '/' || relative[0] == '\\'));
    return absolute ? relative : base + relative;
}

std::uint32_t pickResolution(const SpriteSet& set)
{
    if (set.defaultResolution() != 0) {
        return set.defaultResolution();
    }
    if (set.maxResolution() != 0) {
        return set.maxResolution();
    }
    return set.supportedResolutions().empty() ? 64 : set.supportedResolutions().front();
}

} // namespace

SpriteLooks loadSpriteLooks(const std::vector<std::string>& files, const SpriteLookSource& source, WorldMap& map)
{
    SpriteLooks looks;
    auto nextKey = source.firstTextureKey;
    for (const auto& file : files) {
        const auto path = joinPath(source.directory, file);
        const auto loaded = SpriteMetadataLoader{}.loadFromFile(path);
        if (!loaded.success) {
            auto message = "Failed to load sprite metadata: " + path;
            for (const auto& error : loaded.errors) {
                message += "\n" + error;
            }
            source.reportError(message);
            continue;
        }

        const auto& set = loaded.spriteSet;
        const auto resolution = pickResolution(set);
        const bool loadImages = !(source.skipModelImages && map.spriteModel(set.name()));
        const auto frames = [&](std::vector<SpriteDirectionDefinition> directions)
            -> std::optional<DirectionalSpriteFrames> {
            std::sort(directions.begin(), directions.end(),
                [](const auto& left, const auto& right) { return left.angleDegrees < right.angleDegrees; });
            std::vector<SpriteFrame> views;
            views.reserve(directions.size());
            for (const auto& direction : directions) {
                const auto* image = set.fileFor(direction, resolution);
                if (!image || image->empty()) {
                    return std::nullopt;
                }
                if (loadImages) {
                    map.applyTexture(nextKey, source.loadTexture(joinPath(directoryOf(path), *image),
                        static_cast<int>(resolution), static_cast<int>(resolution)));
                }
                views.push_back({ nextKey++ });
            }
            return views.empty() ? std::nullopt : std::optional(DirectionalSpriteFrames(std::move(views)));
        };

        SpriteLook look;
        auto base = frames(set.directions());
        if (!base) {
            continue;
        }
        look.frames = std::move(*base);
        look.transparentColor = set.transparentColor();
        for (const auto& animation : set.animations()) {
            auto views = frames(animation.directions);
            if (!views) {
                continue;
            }
            SpriteAnimationClip clip;
            clip.name = animation.name;
            clip.frameDurationMs = animation.frameDurationMs;
            clip.loop = animation.loop;
            clip.frames = std::move(*views);
            for (const auto& directions : animation.frames) {
                if (auto frameSet = frames(directions)) {
                    clip.frameSets.push_back(std::move(*frameSet));
                }
            }
            look.animations.push_back(std::move(clip));
        }
        looks[set.name()] = std::move(look);
    }
    return looks;
}
