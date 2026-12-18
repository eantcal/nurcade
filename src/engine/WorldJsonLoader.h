// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2018
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "WorldMap.h"

#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

class WorldJsonLoader {
public:
    struct Result {
        bool success = false;
        int version = 0;
        std::string activeLayerId;
        std::vector<std::string> errors;
    };

    Result loadFromDocument(const nlohmann::json& document, WorldMap& target, const std::string& layerId) const;
    Result loadFromFile(
        const std::string& path,
        WorldMap& target,
        const std::string& layerId = std::string()) const;
    Result loadFromString(
        const std::string& jsonText,
        WorldMap& target,
        const std::string& layerId = std::string()) const;
};
