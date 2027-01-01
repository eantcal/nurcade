// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "../src/render/OpenGLAir.h"

#include <gtest/gtest.h>

namespace {

constexpr float kCell = 512.0f;

std::vector<air::Particle> blastAt(float seconds)
{
    std::vector<air::Particle> list;
    air::addBlast(list, { 1000.0f, 180.0f, 1000.0f }, 0.7f * kCell, kCell, 0.0f, kCell, seconds, 3.4f);
    return list;
}

float hottest(const std::vector<air::Particle>& list)
{
    float heat = 0.0f;
    for (const auto& p : list) heat = std::max(heat, p.heat);
    return heat;
}

} // namespace

TEST(AirTests, AnExplosionIsFireThenSmokeThenNothing)
{
    EXPECT_GT(hottest(blastAt(0.1f)), 0.7f);
    EXPECT_FALSE(blastAt(1.8f).empty());
    EXPECT_FLOAT_EQ(hottest(blastAt(1.8f)), 0.0f);
    EXPECT_TRUE(blastAt(3.4f).empty());
}

TEST(AirTests, AnExplosionStaysBetweenTheFloorAndTheCeiling)
{
    for (float t = 0.0f; t < 3.4f; t += 0.1f) {
        for (const auto& p : blastAt(t)) {
            EXPECT_GE(p.at[1], 0.0f) << t;
            EXPECT_LE(p.at[1], kCell) << t;
        }
    }
}

TEST(AirTests, EveryPictureOfAnExplosionFollowsFromTheOneBefore)
{
    auto one = blastAt(0.60f), next = blastAt(0.61f);
    for (auto* list : { &one, &next }) std::erase_if(*list, [](const auto& p) { return p.kind != air::Kind::Puff; }); // A spark may go out.
    ASSERT_EQ(one.size(), next.size());
    for (std::size_t i = 0; i < one.size(); ++i) {
        EXPECT_LT(std::hypot(one[i].at[0] - next[i].at[0], one[i].at[2] - next[i].at[2]), 0.1f * kCell);
    }
}

TEST(AirTests, SteamComesInJets)
{
    WorldVapor vapor;
    vapor.rise = kCell;
    vapor.width = 0.1f * kCell;
    vapor.spread = 0.5f * kCell;
    vapor.seconds = 1.5f;
    const auto puffs = [&](double time) {
        std::vector<air::Particle> list;
        air::addVapor(list, vapor, 0, time);
        return list.size();
    };
    for (double t = 0.0; t < 12.0; t += 0.25) EXPECT_GT(puffs(t), 0u) << "It never stops.";
    vapor.every = 6.0f;
    bool still = false, blows = false;
    for (double t = 0.0; t < 12.0; t += 0.25) (puffs(t) == 0 ? still : blows) = true;
    EXPECT_TRUE(still && blows);
}

TEST(AirTests, ABeamSwingsAroundItsDirectionOrTurnsAllTheWay)
{
    WorldBeam beam;
    beam.sweep = 1.0f;
    beam.sweepSeconds = 8.0f;
    float least = 9.0f, most = -9.0f;
    for (double t = 0.0; t < 8.0; t += 0.05) {
        const auto now = air::beamAt(beam, t);
        const auto yaw = std::atan2(now.toward[2], now.toward[0]);
        least = std::min(least, yaw);
        most = std::max(most, yaw);
    }
    EXPECT_NEAR(least, -0.5f, 0.01f);
    EXPECT_NEAR(most, 0.5f, 0.01f);
    beam.sweep = 2.0f * std::numbers::pi_v<float>;
    EXPECT_NEAR(air::beamAt(beam, 4.0).toward[0], -1.0f, 1e-3f);
}

TEST(AirTests, TheSkyGoesFromFewCloudsToManyAndBack)
{
    const WorldClouds clouds{ 0.1f, 0.9f, 300.0f };
    float least = 1.0f, most = 0.0f;
    for (double t = 0.0; t < 300.0; t += 1.0) {
        least = std::min(least, air::cloudCover(clouds, t));
        most = std::max(most, air::cloudCover(clouds, t));
        EXPECT_NEAR(air::cloudCover(clouds, t), air::cloudCover(clouds, t + 1.0), 0.02f) << "Slowly.";
    }
    EXPECT_NEAR(least, 0.1f, 0.01f);
    EXPECT_NEAR(most, 0.9f, 0.01f);
    EXPECT_NEAR(air::cloudCover(clouds, 10.0), air::cloudCover(clouds, 310.0), 1e-4f);
}

TEST(AirTests, EveryValueOfTheNoiseIsEquallyCommon)
{
    const auto noise = air::makeNoise();
    for (std::size_t channel = 0; channel < 2; ++channel) {
        std::size_t low = 0;
        for (std::size_t i = channel; i < noise.size(); i += 2) low += noise[i] < 65536 / 4;
        EXPECT_NEAR(static_cast<double>(low) / (noise.size() / 2), 0.25, 0.001);
    }
}
