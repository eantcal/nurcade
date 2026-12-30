#include "ItalianTexts.h"
#include "Language.h"

#include <nlohmann/json.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <regex>
#include <string>

namespace {

const std::filesystem::path kRepository = NURCADE_REPO_DIR;

class LanguageTests : public testing::Test {
protected:
    void SetUp() override
    {
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder / "languages");
        setLanguage(Language::Italian);
    }

    void TearDown() override
    {
        setLanguage(Language::English);
        loadWorldTexts({});
        std::filesystem::remove_all(folder);
    }

    void expectWorldTranslation(const nlohmann::json& text, const std::string& place)
    {
        // Italian has the same word for some names.
        static const std::regex same("Maglev|Reception|Elena|Guide|Open Space");
        if (text.is_string() && !text.get<std::string>().empty() && !std::regex_match(text.get<std::string>(), same)) {
            EXPECT_NE(translated(text.get<std::string>()), text.get<std::string>()) << place;
        }
    }

    // A process of its own runs each test.
    const std::filesystem::path folder = std::filesystem::temp_directory_path()
        / (std::string("nurcade-") + testing::UnitTest::GetInstance()->current_test_info()->name());
};

std::size_t gaps(std::string_view text)
{
    std::size_t count = 0;
    for (auto at = text.find("{}"); at != std::string_view::npos; at = text.find("{}", at + 2)) {
        ++count;
    }
    return count;
}

} // namespace

TEST_F(LanguageTests, LeavesEnglishAsItIs)
{
    setLanguage(Language::English);
    EXPECT_EQ(translated("Mission complete"), "Mission complete");
}

TEST_F(LanguageTests, TranslatesTheMessagesOfTheEngine)
{
    for (const auto& [english, italian] : {
        std::pair{ "", "" },
        std::pair{ "Something else", "Something else" },
        std::pair{ "Turn left", "Gira a sinistra" },
        std::pair{ "Find the red key", "Trova la chiave rossa" },
        std::pair{ "Acquired green key", "Presa la chiave verde" },
        std::pair{ "Acquired flashlight", "Preso: torcia" },
        std::pair{ "Health restored (+25)", "Energia recuperata (+25)" },
        std::pair{ "Weapon acquired: sniper rifle. Press Z to look through the scope.",
            "Nuova arma: fucile di precisione. Premi Z per guardare nel cannocchiale." },
        std::pair{ "Guide: Follow me. I'll show you where the blue key is.",
            "Guida: Seguimi. Ti mostro dov'è la chiave blu." },
        std::pair{ "> Map online", "> Mappa attiva" },
        std::pair{ "TIME                 02:10      +500", "TEMPO                02:10      +500" } }) {
        EXPECT_EQ(translated(english), italian);
    }
}

TEST_F(LanguageTests, ReadsTheTextsOfAWorld)
{
    std::ofstream(folder / "languages" / "it.json") << R"({ "Church": "Chiesa", "Pilot": "Pilota", "Hold on!": "Reggiti!" })";
    loadWorldTexts(folder);
    EXPECT_EQ(translated("Arrived at Church"), "Arrivo: Chiesa");
    EXPECT_EQ(translated("Pilot: Hold on!"), "Pilota: Reggiti!");
    EXPECT_EQ(translated("Saved: Church, 2026-12-30 10:15"), "Salvata: Chiesa, 2026-12-30 10:15");

    for (const auto* broken : { "", "[1, 2]", "{ \"Church\": 3 }", "{ \"Church\"" }) {
        std::ofstream(folder / "languages" / "it.json") << broken;
        loadWorldTexts(folder);
        EXPECT_EQ(translated("Church"), "Church") << broken;
    }
}

TEST_F(LanguageTests, ReadsAloudOnlyWhatHasATranslation)
{
    std::ofstream(folder / "languages" / "it.json") << R"({ "- Find Elena.": "- Trova Elena.", "Hold on!": "Reggiti!" })";
    loadWorldTexts(folder);
    EXPECT_EQ(translatedSpeech("Hold on!\nFind Elena."), "Reggiti! Trova Elena.");
    EXPECT_EQ(translatedSpeech("Turn left"), "Gira a sinistra");
    EXPECT_FALSE(translatedSpeech("Hold on!\nNobody has translated this"));
}

TEST_F(LanguageTests, FindsTheRecordedWords)
{
    std::filesystem::create_directories(folder / "languages" / "it" / "effects");
    std::ofstream(folder / "languages" / "it" / "effects" / "line.wav") << "sound";
    loadWorldTexts(folder);
    EXPECT_EQ(translatedSound("effects/line.ogg"), "languages/it/effects/line.wav");
    EXPECT_EQ(translatedSound("effects/step.ogg"), "effects/step.ogg");
    setLanguage(Language::English);
    EXPECT_EQ(translatedSound("effects/line.ogg"), "effects/line.ogg");
}

TEST_F(LanguageTests, RemembersTheChoiceOfThePlayer)
{
    EXPECT_EQ(readLanguage(folder, "it-IT"), Language::Italian);
    EXPECT_EQ(readLanguage(folder, "it_IT.UTF-8"), Language::Italian);
    EXPECT_EQ(readLanguage(folder, "fr"), Language::English);
    EXPECT_EQ(readLanguage(folder, ""), Language::English);
    writeLanguage(folder, Language::English);
    EXPECT_EQ(readLanguage(folder, "it"), Language::English);
    writeLanguage(folder, Language::Italian);
    EXPECT_EQ(readLanguage(folder, "en"), Language::Italian);
    EXPECT_FALSE(languageFromCode("italian"));
}

TEST_F(LanguageTests, KeepsTheGapsOfEveryText)
{
    for (const auto& [english, italian] : italianTexts()) {
        EXPECT_EQ(gaps(english), gaps(italian)) << english;
        // The rows of the summary are a table.
        if (const std::string_view row = english; row.find("     {}") != row.npos || row.ends_with("RESCUED    {}")) {
            EXPECT_EQ(row.size(), std::string_view(italian).size()) << english;
        }
    }
}

TEST_F(LanguageTests, TranslatesTheWindowsMenus)
{
    std::ifstream input(kRepository / "nuRCADE.rc");
    const std::regex item(R"re(\s*(?:POPUP|MENUITEM) "([^"\\]*))re");
    const std::regex same("File|Audio|OpenGL|Ray caster|English|Italiano|[0-9]+%");
    int count = 0;
    for (std::string line; std::getline(input, line);) {
        std::smatch found;
        if (!std::regex_search(line, found, item, std::regex_constants::match_continuous)) {
            continue;
        }
        const auto name = std::regex_replace(found[1].str(), std::regex("&"), "");
        if (!std::regex_match(name, same)) {
            EXPECT_NE(translated(name), name);
            ++count;
        }
    }
    EXPECT_GT(count, 25);
}

#ifdef NURCADE_STORY_DIR
TEST_F(LanguageTests, TranslatesEveryTextOfTheStory)
{
    loadWorldTexts(kRepository / "res" / "worlds" / "demo_embedded");
    int worlds = 0;
    int recordings = 0;
    for (const auto& entry : std::filesystem::directory_iterator(NURCADE_STORY_DIR)) {
        const auto name = entry.path().filename().string();
        if (!name.ends_with(".world.json")) {
            continue;
        }
        ++worlds;
        std::ifstream input(entry.path(), std::ios::binary);
        const auto world = nlohmann::json::parse(input);
        for (const auto& layer : world.at("layers")) {
            expectWorldTranslation(layer.value("name", nlohmann::json()), name);
        }
        // Every recorded line of the enemies.
        const auto text = world.value("spriteModels", nlohmann::json::object()).dump();
        const std::regex line(R"re("(effects/enemies/[a-z0-9]+/(?:line|alert)-[0-9]\.ogg)")re");
        for (std::sregex_iterator found(text.begin(), text.end(), line), end; found != end; ++found) {
            EXPECT_TRUE(translatedSound((*found)[1]).starts_with("languages/it/")) << (*found)[1];
            ++recordings;
        }
        const auto mission = world.value("mission", nlohmann::json::object());
        for (const auto* field : { "title", "exitName", "exitObjective", "completionTitle", "nextWorldPrompt" }) {
            expectWorldTranslation(mission.value(field, nlohmann::json()), name);
        }
        for (const auto& line : mission.value("briefing", nlohmann::json::array())) {
            expectWorldTranslation(line, name);
        }
        for (const auto& remark : mission.value("remarks", nlohmann::json::array())) {
            expectWorldTranslation(remark.value("text", nlohmann::json()), name);
        }
        const auto captive = mission.value("captive", nlohmann::json::object());
        expectWorldTranslation(captive.value("thanks", nlohmann::json()), name);
        for (const auto* scene : { "landingIntroApproach", "landingIntroAftermath" }) {
            const auto lines = world.value(scene, nlohmann::json::object()).value("lines", nlohmann::json::array());
            for (const auto& line : lines) {
                expectWorldTranslation(line.at("text"), name);
                expectWorldTranslation(line.value("speaker", nlohmann::json()), name);
            }
        }
    }
    EXPECT_GE(worlds, 9);
    EXPECT_GE(recordings, 30);
}
#endif
