#include "Arsenal.h"
#include "Texture.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kStep = 1.0 / 30.0;

// A pistol that the player owns and a locked rifle that fires while the key is held.
class ArsenalTests : public ::testing::Test {
protected:
    ArsenalTests()
    {
        std::filesystem::create_directories(directory);
        write("pistol.json", R"({ "weapon": "old_pistol", "damage": 10, "screenHeightFraction": 0.3,
            "sounds": { "fire": "bang.wav" },
            "ammo": { "magazineSize": 2, "maxAmmo": 5 }, "animations": {
                "idle": { "files": ["a.png"] },
                "fire": { "files": ["a.png", "b.png"], "frameDurationMs": 30, "loop": false },
                "reload": { "files": ["a.png", "b.png"], "frameDurationMs": 30, "loop": false } } })");
        write("rifle.json", R"({ "weapon": "rifle", "ammo": { "magazineSize": 30, "maxAmmo": 60 },
            "fireBehavior": { "automatic": true, "intervalMs": 60, "soundIntervalMs": 1000 }, "animations": {
                "idle": { "files": ["a.png"] },
                "fire": { "files": ["a.png"], "frameDurationMs": 30, "loop": false } } })");
        scene.playerWeapon = { "pistol.json" };
        scene.playerWeapons = { { "pistol.json" }, { "rifle.json", true, false } };
        arsenal.load(scene, source);
    }
    ~ArsenalTests() override { std::filesystem::remove_all(directory); }

    void write(const std::string& name, const std::string& text) const
    {
        std::ofstream(directory / name) << text;
    }

    Arsenal::Action step(Arsenal::Controls controls = {})
    {
        auto action = arsenal.operate(controls);
        action.reloaded = arsenal.advance(kStep, false) || action.reloaded;
        return action;
    }

    static Arsenal::Controls select(std::size_t index)
    {
        Arsenal::Controls controls;
        controls.select[index] = true;
        return controls;
    }

    std::filesystem::path directory = std::filesystem::path(::testing::TempDir())
        / (std::string("nurcade-") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
    std::vector<std::string> errors;
    ArsenalSource source{
        .directory = (directory / "").string(),
        .loadTexture = [](const std::string&, int, int) { return std::make_shared<Texture>(2, 2); },
        .reportError = [this](const std::string& message) { errors.push_back(message); }
    };
    SceneLoader::Scene scene;
    Arsenal arsenal;
    const Arsenal::Controls fire{ .fire = true };
};

TEST_F(ArsenalTests, HoldingTheKeyFiresAPistolOnceAndEmptyMagazinesAreReplaced)
{
    EXPECT_EQ(arsenal.active()->fireSoundPath(), (directory / "").string() + "bang.wav");
    auto action = step(fire);
    EXPECT_TRUE(action.fired);
    EXPECT_TRUE(action.fireSound);
    for (int count = 0; count < 10; ++count) {
        EXPECT_FALSE(step(fire).fired);
    }
    step();
    EXPECT_TRUE(step(fire).fired);
    EXPECT_EQ(arsenal.active()->ammoInMagazine(), 0);

    bool reloaded = false;
    for (int count = 0; count < 10; ++count) {
        reloaded = step().reloaded || reloaded;
    }
    EXPECT_TRUE(reloaded);
    EXPECT_EQ(arsenal.active()->ammoInMagazine(), 2);
    EXPECT_EQ(arsenal.active()->reserveAmmo(), 1);
}

TEST_F(ArsenalTests, LockedWeaponsStayOutOfReachUntilTheyAreFound)
{
    step(select(1));
    EXPECT_EQ(arsenal.activeIndex(), 0u);
    step();
    EXPECT_EQ(arsenal.pickUp("./RIFLE.json"), Arsenal::Pickup::Unlocked);
    EXPECT_EQ(arsenal.activeIndex(), 0u); // The player chooses when to switch.
    step(select(1));
    EXPECT_EQ(arsenal.activeIndex(), 1u);

    int shots = 0;
    int sounds = 0;
    for (int count = 0; count < 12; ++count) {
        const auto action = step(fire);
        shots += action.fired;
        sounds += action.fireSound;
    }
    EXPECT_GT(shots, 3);
    EXPECT_EQ(sounds, 1);

    EXPECT_EQ(arsenal.pickUp("rifle.json"), Arsenal::Pickup::Refilled);
    EXPECT_EQ(arsenal.pickUp("rifle.json"), Arsenal::Pickup::Full);
    EXPECT_EQ(arsenal.pickUp("cannon.json"), Arsenal::Pickup::Unknown);
    EXPECT_EQ(arsenal.displayName("pistol.json"), "old pistol");
}

TEST_F(ArsenalTests, AStateSurvivesLoadingTheWeaponsAgain)
{
    arsenal.unlockAll();
    step(fire);
    step(select(1));
    const auto state = arsenal.state();

    arsenal.load(scene, source);
    EXPECT_FALSE(arsenal.entries()[1].unlocked);
    arsenal.restore(state);
    EXPECT_TRUE(arsenal.entries()[1].unlocked);
    EXPECT_EQ(arsenal.activeIndex(), 1u);
    EXPECT_EQ(arsenal.entries()[0].weapon.ammoInMagazine(), 1);
}

TEST_F(ArsenalTests, EmptyHandsTakeTheFirstWeaponFound)
{
    scene.playerWeapons = { { "pistol.json", true, false }, { "missing.json" } };
    arsenal.load(scene, source);
    EXPECT_EQ(errors.size(), 1u);
    EXPECT_EQ(arsenal.active(), nullptr);
    EXPECT_FALSE(step(fire).fired);
    EXPECT_FALSE(arsenal.refill());
    EXPECT_EQ(arsenal.pickUp("pistol.json"), Arsenal::Pickup::Unlocked);
    ASSERT_NE(arsenal.active(), nullptr);
    EXPECT_FALSE(arsenal.refill());
    EXPECT_TRUE(step(fire).fired);
    EXPECT_TRUE(arsenal.refill());
}

class KnifeTests : public ArsenalTests {
protected:
    KnifeTests()
    {
        write("knife.json", R"({ "weapon": "knife", "damage": 34, "rangeCells": 1.25, "silent": true,
            "animations": { "idle": { "files": ["a.png"] },
                "fire": { "files": ["a.png", "b.png"], "frameDurationMs": 30, "loop": false } } })");
        scene.unarmedWeapon = { "knife.json" };
        arsenal.load(scene, source);
    }

    void wait()
    {
        for (int count = 0; count < 10; ++count) {
            step();
        }
    }

    void emptyTheWeapon()
    {
        for (int shots = 0; shots < 5; ++shots) {
            EXPECT_EQ(arsenal.active()->name(), "old_pistol");
            EXPECT_TRUE(step(fire).fired);
            wait();
        }
    }
};

TEST_F(KnifeTests, ReplacesAWeaponWithoutAmmunition)
{
    emptyTheWeapon();
    EXPECT_FALSE(arsenal.armed());
    EXPECT_EQ(arsenal.active()->name(), "knife");
    EXPECT_TRUE(step(fire).fired);
    wait();

    // An empty weapon can still be chosen, until the player tries to fire it.
    step(select(0));
    EXPECT_EQ(arsenal.active()->name(), "old_pistol");
    wait();
    EXPECT_EQ(arsenal.active()->name(), "old_pistol");
    EXPECT_FALSE(step(fire).fired);
    EXPECT_FALSE(step(fire).fired); // The key is still held.
    EXPECT_EQ(arsenal.active()->name(), "knife");
}

TEST_F(KnifeTests, AmmunitionBringsBackTheWeapon)
{
    emptyTheWeapon();
    const auto empty = arsenal.state();
    ASSERT_NE(arsenal.refill(), nullptr);
    EXPECT_EQ(arsenal.active()->name(), "old_pistol");
    EXPECT_EQ(arsenal.active()->totalAmmo(), 5);

    arsenal.load(scene, source);
    arsenal.restore(empty);
    EXPECT_EQ(arsenal.active()->name(), "knife");
    ASSERT_NE(arsenal.refill(), nullptr);
    EXPECT_EQ(arsenal.active()->name(), "old_pistol");
}

TEST_F(KnifeTests, AnotherLoadedWeaponComesFirst)
{
    arsenal.unlockAll();
    emptyTheWeapon();
    EXPECT_EQ(arsenal.active()->name(), "rifle");
}

TEST_F(KnifeTests, ComesOutWhenThePlayerWants)
{
    step({ .unarmed = true });
    EXPECT_EQ(arsenal.active()->name(), "knife");
    step(select(0));
    step(fire);
    wait();
    step({ .unarmed = true });
    ASSERT_NE(arsenal.refill(), nullptr); // The pistol lacks one round.
    EXPECT_EQ(arsenal.active()->name(), "knife");
}

TEST_F(KnifeTests, AWeaponTakenFromAnEnemyGoesToTheHand)
{
    EXPECT_EQ(arsenal.pickUp("rifle.json", true), Arsenal::Pickup::Unlocked);
    EXPECT_EQ(arsenal.activeIndex(), 1u);
}

TEST_F(ArsenalTests, TheScopeStaysOnUntilTheKeyIsPressedAgainOrTheWeaponReloads)
{
    write("sniper.json", R"({ "weapon": "sniper", "scope": { "zoom": 5 }, "ammo": { "magazineSize": 2, "maxAmmo": 6 }, "animations": {
        "idle": { "files": ["a.png"] },
        "fire": { "files": ["a.png"], "frameDurationMs": 30, "loop": false },
        "reload": { "files": ["a.png", "b.png"], "frameDurationMs": 60, "loop": false } } })");
    scene.playerWeapon = { "sniper.json" };
    scene.playerWeapons = { { "sniper.json" }, { "pistol.json" } };
    arsenal.load(scene, source);
    EXPECT_TRUE(arsenal.hasScope("sniper.json"));
    EXPECT_FALSE(arsenal.hasScope("pistol.json"));

    const Arsenal::Controls aim{ .aim = true };
    step(aim);
    step(aim); // Still the same press.
    EXPECT_DOUBLE_EQ(arsenal.active()->zoom(), 5.0);
    step();
    step(aim);
    EXPECT_DOUBLE_EQ(arsenal.active()->zoom(), 1.0);
    step();
    step(aim);
    step(fire);
    EXPECT_TRUE(arsenal.active()->aiming());
    step({ .reload = true });
    EXPECT_FALSE(arsenal.active()->aiming());

    step(select(1));
    step(aim);
    EXPECT_FALSE(arsenal.active()->aiming()) << "A pistol has no scope.";
}

TEST_F(ArsenalTests, BareHandsFightUntilAWeaponIsFound)
{
    write("fist.json", R"({ "weapon": "fist", "damage": 15, "rangeCells": 1.25, "silent": true,
        "sounds": { "fire": "swing.wav", "hit": "hit.wav" }, "animations": {
            "idle": { "files": ["a.png"] },
            "fire": { "files": ["a.png", "b.png"], "frameDurationMs": 30, "loop": false } } })");
    scene.playerWeapons = { { "pistol.json", true, false } };
    scene.unarmedWeapon = { "fist.json" };
    arsenal.load(scene, source);

    EXPECT_FALSE(arsenal.armed());
    ASSERT_NE(arsenal.active(), nullptr);
    EXPECT_EQ(arsenal.active()->name(), "fist");
    EXPECT_TRUE(arsenal.active()->silent());
    EXPECT_EQ(arsenal.active()->hitSoundPath(), (directory / "").string() + "hit.wav");
    EXPECT_EQ(arsenal.entries().size(), 1u); // Hands take no weapon slot.
    EXPECT_TRUE(step(fire).fired);
    EXPECT_FALSE(step(fire).fired); // One punch for every press.
    EXPECT_FALSE(arsenal.refill());

    const auto unarmed = arsenal.state();
    EXPECT_TRUE(unarmed.activeFile.empty());
    EXPECT_EQ(arsenal.pickUp("pistol.json"), Arsenal::Pickup::Unlocked);
    EXPECT_TRUE(arsenal.armed());
    EXPECT_EQ(arsenal.active()->name(), "old_pistol");

    arsenal.restore(unarmed);
    EXPECT_FALSE(arsenal.armed());
    EXPECT_EQ(arsenal.active()->name(), "fist");
}

} // namespace

TEST_F(ArsenalTests, TheDifficultyChangesHowMuchAWeaponCarries)
{
    source.ammo = 1.5;
    arsenal.load(scene, source);
    EXPECT_EQ(arsenal.entries()[0].weapon.maxAmmo(), 8);
    EXPECT_EQ(arsenal.entries()[1].weapon.totalAmmo(), 90);
    EXPECT_EQ(arsenal.entries()[1].weapon.magazineSize(), 30);
}
