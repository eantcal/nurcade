// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>
#include <cctype>
#include <string>

inline std::string lowerCopy(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

inline bool containsIgnoreCase(const std::string& value, const std::string& needle)
{
    return lowerCopy(value).find(lowerCopy(needle)) != std::string::npos;
}

inline bool equalsIgnoreCase(const std::string& value, const std::string& other)
{
    return lowerCopy(value) == lowerCopy(other);
}
