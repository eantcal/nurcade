// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SceneAssets.h"

#include "Language.h"
#include "Companion.h"
#include "Guide.h"
#include "SpriteLooks.h"
#include "TextureLoader.h"
#include "WorldJsonLoader.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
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
    std::string text(std::filesystem::file_size(worldFile), '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    m_document = nlohmann::json::parse(text, nullptr, false);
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

std::string SceneAssets::directory() const
{
    return m_directory.empty() ? std::string() : (m_directory / "").string();
}

SceneAssets::ImageKey SceneAssets::imageKey(const std::filesystem::path& file, int width, int height)
{
    return { file.lexically_normal().string(), width, height };
}

void SceneAssets::preload(const std::vector<ImageKey>& images)
{
    std::vector<std::pair<const ImageKey, std::shared_ptr<Texture>>*> missing;
    for (const auto& image : images) {
        if (const auto [entry, added] = m_textures.try_emplace(image); added) {
            missing.push_back(&*entry);
        }
    }
    std::atomic<std::size_t> next = 0;
    const auto decode = [&] {
        for (auto index = next++; index < missing.size(); index = next++) {
            auto& [image, loaded] = *missing[index];
            loaded = std::apply(loadTextureFromFile, image);
        }
    };
    {
        std::vector<std::jthread> workers;
        const auto count = std::min<std::size_t>({ missing.size(), std::thread::hardware_concurrency(), 16 });
        for (std::size_t worker = 1; worker < count; ++worker) {
            workers.emplace_back(decode);
        }
        decode();
    }
    for (const auto* entry : missing) {
        if (!entry->second) {
            std::cerr << "Cannot load the image " << std::get<0>(entry->first) << '\n';
        }
    }
}

std::shared_ptr<Texture> SceneAssets::texture(const std::filesystem::path& file, int width, int height)
{
    const auto key = imageKey(file, width, height);
    preload({ key });
    return m_textures.at(key);
}

LoadedScene SceneAssets::load(const std::string& layerId,
    const std::optional<SceneLoader::PlayerStart>& start, Combat& combat, Arsenal& arsenal)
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
    loadWorldTexts(m_directory);
    const auto& scene = loaded.scene;
    result.layer = scene.activeLayerId;

    std::vector<std::pair<MapCell::TextureResourceKey, ImageKey>> panels;
    std::vector<ImageKey> images;
    for (const auto& [id, image] : map.getTextureList()) {
        const auto key = std::stoi(id, nullptr, 16);
        const bool nativeSize = (key == MapCell::TRANSPARENT_TEXTURE_KEY && map.panorama360())
            || map.usesSurfaceTexture(key) || map.usesModelTexture(key) || (key != 0 && key == map.solarSkyMask());
        const auto size = nativeSize ? 0 : kCellSize;
        auto file = m_directory / image;
        if (!file.has_extension()) {
            file += ".bmp";
        }
        panels.emplace_back(key, images.emplace_back(imageKey(file, size, size)));
    }
    preload(images);
    for (const auto& [key, image] : panels) {
        map.applyTextureToPanel(key, m_textures.at(image));
    }
    if (!map.getTexture(MapCell::TRANSPARENT_TEXTURE_KEY)) {
        map.applyTextureToPanel(MapCell::TRANSPARENT_TEXTURE_KEY,
            texture(m_directory / "clouds.bmp", kProjectionSize, kProjectionSize));
    }

    if (start || scene.hasPlayerStart) {
        const auto& place = start ? *start : scene.playerStart;
        map.setPlayerStartCell(place.xCell, place.yCell, place.facingDegrees);
    }
    result.camera = std::make_unique<Player>(4 * kCellSize, 4 * kCellSize,
        kFieldOfViewDegrees, kProjectionSize, kProjectionSize);
    if (map.hasPlayerStart()) {
        auto& camera = *result.camera;
        const auto [column, row] = map.getPlayerCellPos();
        camera.setPos({ column * map.getCellDx(), row * map.getCellDy() });
        camera.faceDegrees(map.getPlayerFacingDegrees());
    }

    const auto loadTexture = [this](const std::string& file, int width, int height) {
        return texture(file, width, height);
    };
    const auto looks = loadSpriteLooks(scene.spriteSets, {
        .directory = directory(),
        .firstTextureKey = kFirstSpriteTexture,
        .skipModelImages = true,
        .loadTexture = loadTexture,
        .reportError = [](const std::string& message) { throw std::runtime_error(message); }
    }, map);
    combat.clear();
    for (const auto& instance : scene.spriteInstances) {
        const auto index = combat.spawn(
            instance, looks, map, result.sprites, kCellSize, m_worldFile, result.layer);
        if (index && Guide::isGuide(instance)) {
            Guide::prepare(*result.sprites.get(*index), start ? &*start : nullptr, kCellSize);
            result.guideSprite = *index;
        }
        if (index && Companion::isCompanion(instance)) {
            result.companionSprite = *index;
        }
    }
    arsenal.load(scene, {
        .directory = directory(),
        .loadTexture = loadTexture,
        .reportError = [](const std::string& message) { std::cerr << message << '\n'; },
        .ammo = rulesOf(combat.difficulty).ammo
    });

    result.playerStats = scene.playerStats;
    result.music = scene.backgroundMusic;
    result.lighting = { scene.brightness, std::max(1.0, scene.depthShading) };
    return result;
}
