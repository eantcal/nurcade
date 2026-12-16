// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLDaylight.h"
#include "VirtualClock.h"

#include <gtest/gtest.h>

#include <cmath>

TEST(VirtualClockTests, StartsInTheMorning)
{
    VirtualClock clock;
    EXPECT_DOUBLE_EQ(clock.hours(), 8.0);
    EXPECT_EQ(clock.text(), "08:00");
}

TEST(VirtualClockTests, FiveRealMinutesAreOneGameHour)
{
    VirtualClock clock;
    for (int step = 0; step < 5 * 60 * 60; ++step) {
        clock.advance(1.0 / 60.0);
    }
    EXPECT_NEAR(clock.hours(), 9.0, 1e-6);
    EXPECT_EQ(clock.minuteOfDay(), 9 * 60);
    EXPECT_EQ(clock.text(), "09:00");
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
    EXPECT_EQ(clock.text(), "08:00");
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
        return std::asin(daylight::at(hour).direction[1]) * 180.0 / 3.14159265358979;
    };
    EXPECT_NEAR(elevation(8.0), 23.0, 1e-3);
    EXPECT_NEAR(elevation(12.0), 61.0, 1e-3);
    EXPECT_NEAR(elevation(18.0), 7.0, 1e-3);
    EXPECT_FLOAT_EQ(daylight::at(18.0).direct[0], 1.1f);
}

TEST(DaylightTests, SunMovesContinuouslyAndStaysAboveTheHorizon)
{
    auto previous = daylight::at(0.0);
    for (int minute = 1; minute <= 24 * 60; ++minute) {
        const auto sun = daylight::at(minute / 60.0);
        EXPECT_GT(sun.direction[1], 0.0f) << minute;
        const auto dot = sun.direction[0] * previous.direction[0] + sun.direction[1] * previous.direction[1]
            + sun.direction[2] * previous.direction[2];
        EXPECT_GT(dot, 0.999f) << minute;
        previous = sun;
    }
    EXPECT_EQ(daylight::at(0.0).direct, daylight::Vec3{});
    EXPECT_EQ(daylight::at(4.0).direct, daylight::Vec3{});
    EXPECT_LT(daylight::at(0.0).ambient[0], daylight::at(12.0).ambient[0]);
}
