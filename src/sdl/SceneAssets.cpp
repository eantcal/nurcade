// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SceneAssets.h"

#include "SpriteLooks.h"
#include "TextureLoader.h"
#include "WorldJsonLoader.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

constexpr int kCellSize = 512;
constexpr int kProjectionSize = 1024;
constexpr int kFieldOfViewDegrees = 60;
constexpr MapCell::TextureResourceKey kFirstSpriteTexture = 0x100;

[[noreturn]] void fail(std::string message, const std::vector<std::string>& errors)
{
    for (const auto& error : errors) {
        message += "\n" + error;
    }
    throw std::runtime_error(message);
}

} // namespace

SceneAssets::SceneAssets(const std::filesystem::path& worldFile)
    : m_worldFile(worldFile.string())
    , m_directory(worldFile.parent_path())
{
    std::ifstream input(worldFile, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open the world file " + worldFile.string());
    }
    m_document = nlohmann::json::parse(input, nullptr, false);
    if (!m_document.is_object()) {
        throw std::runtime_error("Not a JSON world file: " + worldFile.string());
    }
    if (const auto layers = m_document.find("layers"); layers != m_document.end() && layers->is_array()) {
        for (const auto& layer : *layers) {
            if (layer.is_object() && layer.contains("id") && layer["id"].is_string()) {
                m_layers.push_back(layer["id"].get<std::string>());
            }
        }
    }
    for (const auto* name : { "startLayer", "activeLayer" }) {
        const auto value = m_document.find(name);
        if (m_startLayer.empty() && value != m_document.end() && value->is_string()) {
            m_startLayer = value->get<std::string>();
        }
    }
}

std::shared_ptr<Texture> SceneAssets::texture(const std::filesystem::path& file, int width, int height)
{
    const auto [entry, added] = m_textures.try_emplace({ file.lexically_normal().string(), width, height });
    if (added) {
        entry->second = loadTextureFromFile(file.string(), width, height);
        if (!entry->second) {
            std::cerr << "Cannot load the image " << file << '\n';
        }
    }
    return entry->second;
}

LoadedScene SceneAssets::load(const std::string& layerId, Combat& combat)
{
    LoadedScene result;
    result.map = std::make_unique<WorldMap>();
    auto& map = *result.map;
    const auto world = WorldJsonLoader{}.loadFromDocument(m_document, map, layerId);
    if (!world.success) {
        fail("Cannot load the world.", world.errors);
    }
    const auto loaded = SceneLoader{}.loadFromDocument(m_document, layerId);
    if (!loaded.success) {
        fail("Cannot load the scene.", loaded.errors);
    }
    const auto& scene = loaded.scene;
    result.layer = scene.activeLayerId;

    for (const auto& [id, image] : map.getTextureList()) {
        const auto key = std::stoi(id, nullptr, 16);
        const bool nativeSize = (key == MapCell::TRANSPARENT_TEXTURE_KEY && map.panorama360())
            || map.usesSurfaceTexture(key) || map.usesModelTexture(key) || (key != 0 && key == map.solarSkyMask());
        const auto size = nativeSize ? 0 : kCellSize;
        auto file = m_directory / image;
        if (!file.has_extension()) {
            file += ".bmp";
        }
        map.applyTextureToPanel(key, texture(file, size, size));
    }
    if (!map.getTexture(MapCell::TRANSPARENT_TEXTURE_KEY)) {
        map.applyTextureToPanel(MapCell::TRANSPARENT_TEXTURE_KEY,
            texture(m_directory / "clouds.bmp", kProjectionSize, kProjectionSize));
    }

    if (scene.hasPlayerStart) {
        const auto& start = scene.playerStart;
        map.setPlayerStartCell(start.xCell, start.yCell, start.facingDegrees);
    }
    result.camera = std::make_unique<Player>(4 * kCellSize, 4 * kCellSize,
        kFieldOfViewDegrees, kProjectionSize, kProjectionSize);
    if (map.hasPlayerStart()) {
        auto& camera = *result.camera;
        const auto [column, row] = map.getPlayerCellPos();
        camera.setPos({ column * map.getCellDx(), row * map.getCellDy() });
        const auto ray = std::lround(map.getPlayerFacingDegrees() * camera.deg360() / 360.0);
        camera.setAlpha(static_cast<int>(ray) - camera.degHalfVisual());
    }

    const auto looks = loadSpriteLooks(scene.spriteSets, {
        .directory = m_directory.empty() ? std::string() : (m_directory / "").string(),
        .firstTextureKey = kFirstSpriteTexture,
        .skipModelImages = true,
        .loadTexture = [this](const std::string& file, int width, int height) { return texture(file, width, height); },
        .reportError = [](const std::string& message) { throw std::runtime_error(message); }
    }, map);
    combat.clear();
    for (const auto& instance : scene.spriteInstances) {
        const auto index = combat.spawn(
            instance, looks, map, result.sprites, kCellSize, m_worldFile, result.layer);
        if (index && instance.name == "mission_guide" && !isActorInstance(instance)) {
            auto& guide = *result.sprites.get(*index);
            guide.followsGround = true;
            guide.solidBody = true;
            guide.collisionRadius = std::max(guide.collisionRadius, guide.scale * 0.43);
        }
    }

    result.playerStats = scene.playerStats;
    result.lighting = { scene.brightness, std::max(1.0, scene.depthShading) };
    return result;
}
