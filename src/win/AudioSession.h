// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <filesystem>

// Earlier versions set the volume of the whole program for every sound, and Windows remembers the last one.
// Sets it back to 100% once for each copy of the player. Later the volume mixer of Windows belongs to the user.
void restoreProgramVolume(const std::filesystem::path& settingsDirectory);
