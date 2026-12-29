// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <string>
#include <utility>

#include <windows.h>

// From UTF-8. Texts from Windows itself, such as file names, may still be in the code page of the system.
inline std::wstring wideText(const std::string& text)
{
    for (const auto& [codePage, flags] : { std::pair<UINT, DWORD>{ CP_UTF8, MB_ERR_INVALID_CHARS }, { CP_ACP, 0 } }) {
        const auto size = static_cast<int>(text.size());
        const auto length = MultiByteToWideChar(codePage, flags, text.data(), size, nullptr, 0);
        if (length > 0) {
            std::wstring wide(static_cast<std::size_t>(length), L'\0');
            MultiByteToWideChar(codePage, flags, text.data(), size, wide.data(), length);
            return wide;
        }
    }
    return {};
}
