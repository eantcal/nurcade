// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "Combat.h"
#include "OpenGLRenderer.h"
#include "Player.h"
#include "SceneLoader.h"
#include "SpriteCollection.h"
#include "Texture.h"
#include "WorldMap.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

struct LoadedScene {
    std::unique_ptr<WorldMap> map;
    std::unique_ptr<Player> camera;
    SpriteCollection sprites;
    OpenGLLighting lighting;
    SceneLoader::CombatStats playerStats;
    std::string layer;
};

// Reads the levels of one world file. Images are decoded once and shared between levels.
class SceneAssets {
public:
    static constexpr double wallProjectionScale = 500'000.0;

    explicit SceneAssets(const std::filesystem::path& worldFile);

    // Level identifiers in file order. Empty for worlds without levels.
    const std::vector<std::string>& layers() const noexcept { return m_layers; }
    const std::string& startLayer() const noexcept { return m_startLayer; }

    // Also fills the combat with the level's actors and props, as its ledger remembers them.
    // Throws when the level cannot be loaded.
    LoadedScene load(const std::string& layerId, Combat& combat);

private:
    std::shared_ptr<Texture> texture(const std::filesystem::path& file, int width, int height);

    std::string m_worldFile;
    std::filesystem::path m_directory;
    nlohmann::json m_document;
    std::vector<std::string> m_layers;
    std::string m_startLayer;
    std::map<std::tuple<std::string, int, int>, std::shared_ptr<Texture>> m_textures;
};
