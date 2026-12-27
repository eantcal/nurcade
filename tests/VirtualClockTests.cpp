// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLDaylight.h"
#include "VirtualClock.h"

#include <gtest/gtest.h>

#include <cmath>

TEST(VirtualClockTests, StartsAtDusk)
{
    VirtualClock clock;
    EXPECT_DOUBLE_EQ(clock.hours(), 19.5);
    EXPECT_EQ(clock.text(), "19:30");
}

TEST(VirtualClockTests, FiveRealMinutesAreOneGameHour)
{
    VirtualClock clock;
    for (int step = 0; step < 5 * 60 * 60; ++step) {
        clock.advance(1.0 / 60.0);
    }
    EXPECT_NEAR(clock.hours(), 20.5, 1e-6);
    EXPECT_EQ(clock.minuteOfDay(), 20 * 60 + 30);
    EXPECT_EQ(clock.text(), "20:30");
}

TEST(VirtualClockTests, WrapsAtMidnight)
{
    VirtualClock clock;
    clock.setHour(23.5);
    clock.advance(5.0 * 60.0);
    EXPECT_NEAR(clock.hours(), 0.5, 1e-9);
    EXPECT_EQ(clock.text(), "00:30");

    clock.setHour(-1.0);
    EXPECT_DOUBLE_EQ(clock.hours(), 23.0);
    clock.reset();
    EXPECT_EQ(clock.text(), "19:30");
}

TEST(VirtualClockTests, TextTruncatesToTheMinute)
{
    VirtualClock clock;
    clock.setHour(12.0 + 59.9 / 60.0);
    EXPECT_EQ(clock.text(), "12:59");
}

TEST(DaylightTests, PresetHoursKeepTheOriginalSun)
{
    // 08:00, 12:00 and 18:00 match the former morning, noon and sunset presets.
    const auto elevation = [](double hour) {
        return std::asin(solar::at(hour).direction[1]) * 180.0 / 3.14159265358979;
    };
    EXPECT_NEAR(elevation(8.0), 23.0, 1e-3);
    EXPECT_NEAR(elevation(12.0), 61.0, 1e-3);
    EXPECT_NEAR(elevation(18.0), 7.0, 1e-3);
    EXPECT_FLOAT_EQ(solar::at(18.0).direct[0], 1.1f);
}

TEST(DaylightTests, TheGameStartsAtDuskWithTheCityLightsOn)
{
    const auto start = solar::at(VirtualClock::startHour);
    EXPECT_GT(start.direct[0], 0.0f);
    EXPECT_LT(start.direct[0], solar::at(18.0).direct[0] * 0.5f);
    EXPECT_GT(solar::cityLights(start), 0.5f);
    EXPECT_FLOAT_EQ(solar::cityLights(solar::at(12.0)), 0.0f);
    EXPECT_FLOAT_EQ(solar::cityLights(solar::at(0.0)), 1.0f);
}

TEST(DaylightTests, SunMovesContinuouslyAndStaysAboveTheHorizon)
{
    auto previous = solar::at(0.0);
    for (int minute = 1; minute <= 24 * 60; ++minute) {
        const auto sun = solar::at(minute / 60.0);
        EXPECT_GT(sun.direction[1], 0.0f) << minute;
        const auto dot = sun.direction[0] * previous.direction[0] + sun.direction[1] * previous.direction[1]
            + sun.direction[2] * previous.direction[2];
        EXPECT_GT(dot, 0.999f) << minute;
        previous = sun;
    }
    EXPECT_EQ(solar::at(0.0).direct, solar::Vec3{});
    EXPECT_EQ(solar::at(4.0).direct, solar::Vec3{});
    EXPECT_LT(solar::at(0.0).ambient[0], solar::at(12.0).ambient[0]);
}
