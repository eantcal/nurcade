// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Language.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace {

constexpr std::string_view kGap = "{}";
constexpr std::size_t kMostRemembered = 2048; // The clock alone gives a new text every minute.

struct Pattern {
    std::vector<std::string> english; // The fixed parts around the gaps.
    std::vector<std::string> translation;
    std::size_t length = 0; // Of the fixed English parts.
};

std::vector<std::string> split(std::string_view text)
{
    std::vector<std::string> parts;
    for (auto gap = text.find(kGap); gap != std::string_view::npos; gap = text.find(kGap)) {
        parts.emplace_back(text.substr(0, gap));
        text.remove_prefix(gap + kGap.size());
    }
    parts.emplace_back(text);
    return parts;
}

// What stands in the gaps, or nothing when the text has another form.
std::optional<std::vector<std::string>> match(const Pattern& pattern, const std::string& text)
{
    const auto& parts = pattern.english;
    const auto& last = parts.back();
    if (text.size() < pattern.length + parts.size() - 1 || !text.starts_with(parts.front()) || !text.ends_with(last)) {
        return std::nullopt;
    }
    std::vector<std::string> gaps;
    auto start = parts.front().size();
    for (std::size_t index = 1; index < parts.size(); ++index) {
        const auto end = index + 1 == parts.size() ? text.size() - last.size() : text.find(parts[index], start + 1);
        if (end == std::string::npos || end <= start || end + last.size() > text.size()) {
            return std::nullopt;
        }
        gaps.push_back(text.substr(start, end - start));
        start = end + parts[index].size();
    }
    return gaps;
}

std::string withoutExtension(const std::string& file)
{
    const auto dot = file.rfind('.');
    return file.substr(0, dot == std::string::npos || file.find('/', dot) != std::string::npos ? file.size() : dot);
}

class Translator {
public:
    using Texts = std::unordered_map<std::string, std::string>;

    void set(const Texts& player, Texts world, Texts sounds)
    {
        m_player.clear();
        m_patterns.clear();
        for (const auto& [english, translation] : player) {
            add(m_player, english, translation);
        }
        // The most precise one wins.
        std::sort(m_patterns.begin(), m_patterns.end(), [](const Pattern& a, const Pattern& b) {
            return a.length != b.length ? a.length > b.length : a.english < b.english;
        });
        m_world = std::move(world);
        m_sounds = std::move(sounds);
        m_remembered.clear();
    }

    bool empty() const noexcept
    {
        return m_player.empty() && m_patterns.empty() && m_world.empty();
    }

    const std::string& sound(const std::string& file) const
    {
        const auto found = m_sounds.find(withoutExtension(file));
        return found == m_sounds.end() ? file : found->second;
    }

    const std::string& operator()(const std::string& text)
    {
        if (const auto known = m_remembered.find(text); known != m_remembered.end()) {
            return known->second;
        }
        auto result = translate(text).value_or(text);
        if (m_remembered.size() >= kMostRemembered) {
            m_remembered.clear();
        }
        return m_remembered.emplace(text, std::move(result)).first->second;
    }

private:
    void add(Texts& texts, const std::string& english, const std::string& translation)
    {
        if (english.find(kGap) == std::string::npos) {
            texts.emplace(english, translation);
            return;
        }
        Pattern pattern{ split(english), split(translation) };
        for (const auto& part : pattern.english) {
            pattern.length += part.size();
        }
        m_patterns.push_back(std::move(pattern));
    }

    // Nothing when no part of the text has a translation.
    std::optional<std::string> translate(const std::string& text) const
    {
        for (const auto* texts : { &m_world, &m_player }) {
            if (const auto found = texts->find(text); found != texts->end()) {
                return found->second;
            }
        }
        if (text.starts_with("> ")) { // A line of the classic view.
            const auto line = translate(text.substr(2));
            return line ? std::optional("> " + *line) : std::nullopt;
        }
        // Somebody speaks.
        if (const auto colon = text.find(": "); colon != std::string::npos) {
            const auto speaker = text.substr(0, colon);
            if (speaker == "Guide" || m_world.contains(speaker)) {
                const auto words = text.substr(colon + 2);
                return translate(speaker).value_or(speaker) + ": " + translate(words).value_or(words);
            }
        }
        // Some messages are a sequence of sentences.
        for (auto end = text.find_first_of(".!?"); end != std::string::npos; end = text.find_first_of(".!?", end + 1)) {
            if (end + 2 >= text.size() || text[end + 1] != ' ') {
                continue;
            }
            const auto first = translate(text.substr(0, end + 1));
            const auto rest = translate(text.substr(end + 2));
            if (first || rest) {
                return first.value_or(text.substr(0, end + 1)) + " " + rest.value_or(text.substr(end + 2));
            }
        }
        for (const auto& pattern : m_patterns) {
            if (const auto gaps = match(pattern, text)) {
                std::string result = pattern.translation.front();
                for (std::size_t index = 0; index < gaps->size(); ++index) {
                    result += translate((*gaps)[index]).value_or((*gaps)[index]) + pattern.translation[index + 1];
                }
                return result;
            }
        }
        // An objective becomes a sentence in the mouth of the guide.
        if (text.size() > 1 && text.back() == '.') {
            if (const auto bare = translate(text.substr(0, text.size() - 1))) {
                return *bare + ".";
            }
        }
        return std::nullopt;
    }

    Texts m_player;
    Texts m_world;
    Texts m_sounds; // By the path of the English one, without its extension.
    std::vector<Pattern> m_patterns;
    Texts m_remembered;
};

Translator& italian()
{
    static Translator translator;
    return translator;
}

Language g_language = Language::English;

std::filesystem::path choiceFile(const std::filesystem::path& settingsDirectory)
{
    return settingsDirectory / "language.txt";
}

} // namespace

std::string_view languageCode(Language language) noexcept
{
    return language == Language::Italian ? "it" : "en";
}

std::optional<Language> languageFromCode(std::string_view code) noexcept
{
    const auto name = code.substr(0, code.find_first_of("-_."));
    for (const auto language : { Language::English, Language::Italian }) {
        if (name == languageCode(language)) {
            return language;
        }
    }
    return std::nullopt;
}

bool hasTranslation() noexcept
{
    return !italian().empty();
}

Language language() noexcept
{
    return hasTranslation() ? g_language : Language::English;
}

void setLanguage(Language language)
{
    g_language = language;
}

Language readLanguage(const std::filesystem::path& settingsDirectory, std::string_view systemLocale)
{
    std::string code;
    std::ifstream(choiceFile(settingsDirectory)) >> code;
    const auto chosen = languageFromCode(code);
    return chosen ? *chosen : languageFromCode(systemLocale).value_or(Language::English);
}

void writeLanguage(const std::filesystem::path& settingsDirectory, Language language)
{
    std::ofstream(choiceFile(settingsDirectory)) << languageCode(language) << '\n';
}

void loadWorldTexts(const std::filesystem::path& worldDirectory)
{
    const auto read = [&](const char* name) {
        std::unordered_map<std::string, std::string> texts;
        std::ifstream input(worldDirectory / "languages" / name, std::ios::binary);
        const auto document = nlohmann::json::parse(input, nullptr, false);
        if (document.is_object()) {
            for (const auto& [english, translation] : document.items()) {
                if (translation.is_string()) {
                    texts.emplace(english, translation.get<std::string>());
                }
            }
        }
        return texts;
    };

    std::unordered_map<std::string, std::string> sounds;
    std::error_code error;
    const auto recordings = worldDirectory / "languages" / "it";
    for (std::filesystem::recursive_directory_iterator file(recordings, error), end; !error && file != end; file.increment(error)) {
        if (file->is_regular_file(error)) {
            const auto name = file->path().lexically_relative(recordings).generic_string();
            sounds.emplace(withoutExtension(name), "languages/it/" + name);
        }
    }
    italian().set(read("it-player.json"), read("it.json"), std::move(sounds));
}

std::string translated(const std::string& english)
{
    return language() == Language::Italian && !english.empty() ? italian()(english) : english;
}

std::string translatedSound(const std::string& file)
{
    return language() == Language::Italian ? italian().sound(file) : file;
}

std::optional<std::string> translatedSpeech(const std::string& english)
{
    std::string speech;
    std::istringstream lines(english);
    for (std::string line; std::getline(lines, line);) {
        auto words = translated(line);
        if (words == line && !line.empty()) {
            // The objectives of a briefing are read without their dash.
            const auto objective = "- " + line;
            words = translated(objective);
            if (words == objective) {
                return std::nullopt;
            }
            words.erase(0, words.starts_with("- ") ? 2 : 0);
        }
        speech += (speech.empty() ? "" : " ") + words;
    }
    return speech;
}
