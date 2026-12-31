#include "Language.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class LanguageTests : public testing::Test {
protected:
    void SetUp() override
    {
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder / "languages");
        std::ofstream(folder / "languages" / "it-player.json") << R"({
            "Turn left": "Gira a sinistra", "Find the {} key": "Trova la chiave {}", "red": "rossa", "Guide": "Guida",
            "Follow me.": "Seguimi.", "I'll show you where the {} key is.": "Ti mostro dov'è la chiave {}.",
            "Arrived at {}": "Arrivo: {}", "Saved: {}, {}": "Salvata: {}, {}", "> {}": "> {}", "Map online": "Mappa attiva" })";
        setLanguage(Language::Italian);
        loadWorldTexts(folder);
    }

    void TearDown() override
    {
        setLanguage(Language::English);
        loadWorldTexts({});
        std::filesystem::remove_all(folder);
    }

    // A process of its own runs each test.
    const std::filesystem::path folder = std::filesystem::temp_directory_path()
        / (std::string("nurcade-") + testing::UnitTest::GetInstance()->current_test_info()->name());
};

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
        std::pair{ "Guide: Follow me. I'll show you where the red key is.", "Guida: Seguimi. Ti mostro dov'è la chiave rossa." },
        std::pair{ "> Map online", "> Mappa attiva" } }) {
        EXPECT_EQ(translated(english), italian);
    }
}

TEST_F(LanguageTests, StaysInEnglishWithoutATranslation)
{
    EXPECT_TRUE(hasTranslation());
    loadWorldTexts(folder / "nothing");
    EXPECT_FALSE(hasTranslation());
    EXPECT_EQ(language(), Language::English);
    EXPECT_EQ(translated("Turn left"), "Turn left");
    // The choice waits for a game that has one.
    loadWorldTexts(folder);
    EXPECT_EQ(language(), Language::Italian);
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
