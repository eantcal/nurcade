// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#pragma once

#include "Voice.h"

#include <memory>
#include <string>

class TextToSpeechPlayer {
public:
	TextToSpeechPlayer();
	~TextToSpeechPlayer();

	TextToSpeechPlayer(const TextToSpeechPlayer&) = delete;
	TextToSpeechPlayer& operator=(const TextToSpeechPlayer&) = delete;

	// Loads the voice in the background, so that the first text does not wait for it.
	void prepare();
	// Returns at once. The text is spoken a little later and replaces the previous one.
	// False reports a problem with an earlier text.
	bool speak(const std::string& text, Voice voice = Voice::Guide, std::string* error = nullptr);
	void stop() noexcept;
	std::string backendName() const;

private:
	struct Impl;

	std::unique_ptr<Impl> m_impl;
};
