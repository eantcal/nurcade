// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <span>
#include <utility>

// The Italian texts of the engine and the players. Each {} takes a part of the English text, in the same order.
std::span<const std::pair<const char*, const char*>> italianTexts() noexcept;
