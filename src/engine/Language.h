// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// The game and its worlds are written in English. The other languages take the place of a text only when it is
// shown, so messages, saved games and voices never depend on the language. Only the main thread may use these.
enum class Language { English, Italian };

std::string_view languageCode(Language language) noexcept; // "en" or "it".
// Also understands a locale, such as "it-IT" or "it_IT.UTF-8".
std::optional<Language> languageFromCode(std::string_view code) noexcept;

Language language() noexcept;
void setLanguage(Language language);

// The choice of the player. Without one, the language of the system.
Language readLanguage(const std::filesystem::path& settingsDirectory, std::string_view systemLocale);
void writeLanguage(const std::filesystem::path& settingsDirectory, Language language);

// A world has its own texts in languages/it.json: an object from each English text to the Italian one.
// A world without that file stays in English.
void loadWorldTexts(const std::filesystem::path& worldDirectory);

// Recorded words also have a translation: languages/it/effects/line.wav takes the place of effects/line.ogg.
// Returns the path to play, relative to the world like the given one.
std::string translatedSound(const std::string& file);

// A text to read aloud, one paragraph per line. Nothing when a part has no translation:
// a voice should not read another language.
std::optional<std::string> translatedSpeech(const std::string& english);

// The text in the current language, in UTF-8. What nobody has translated comes back as it is.
std::string translated(const std::string& english);
