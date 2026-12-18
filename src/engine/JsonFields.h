// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <nlohmann/json.hpp>

#include <string>

// Optional fields of a JSON object. A missing field or one of another type gives the fallback.

inline double readJsonDouble(const nlohmann::json& node, const char* name, double fallback)
{
    const auto field = node.find(name);
    return field != node.end() && field->is_number() ? field->get<double>() : fallback;
}

inline int readJsonInt(const nlohmann::json& node, const char* name, int fallback)
{
    const auto field = node.find(name);
    return field != node.end() && field->is_number_integer() ? field->get<int>() : fallback;
}

inline bool readJsonBool(const nlohmann::json& node, const char* name, bool fallback)
{
    const auto field = node.find(name);
    return field != node.end() && field->is_boolean() ? field->get<bool>() : fallback;
}

inline std::string readJsonString(const nlohmann::json& node, const char* name, const std::string& fallback)
{
    const auto field = node.find(name);
    return field != node.end() && field->is_string() ? field->get<std::string>() : fallback;
}
