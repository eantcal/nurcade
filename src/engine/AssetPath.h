// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "TextCompare.h"

#include <algorithm>
#include <string>
#include <utility>

// Paths written in world and metadata files. Either kind of slash works.

// Ends with a separator unless it is empty.
inline std::string directoryOf(const std::string& path)
{
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

// The base is a result of directoryOf(). Absolute paths do not need it.
inline std::string joinPath(const std::string& base, const std::string& relative)
{
    const bool absolute = (relative.size() > 1 && relative[1] == ':')
        || (!relative.empty() && (relative[0] == '/' || relative[0] == '\\'));
    return absolute ? relative : base + relative;
}

// Compares two references to a file as an author may have written them.
inline bool sameAssetFile(const std::string& left, const std::string& right)
{
    const auto normalized = [](std::string path) {
        std::replace(path.begin(), path.end(), '\\', '/');
        while (path.starts_with("./")) {
            path.erase(0, 2);
        }
        return lowerCopy(std::move(path));
    };
    return normalized(left) == normalized(right);
}
