// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <algorithm>
#include <string>

inline void replaceAllInPlace(std::string& text, const std::string& from, const std::string& to)
{
    for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
}

// Names in world files use underscores instead of spaces.
inline std::string prettifyEventName(std::string name)
{
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

// Fills the {name} and {amount} placeholders of a message template set by the world.
inline std::string formatEventMessage(std::string text, const std::string& name, const std::string& amount = {})
{
    replaceAllInPlace(text, "{name}", name);
    replaceAllInPlace(text, "{amount}", amount);
    return text;
}
