// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Voice.h"

#include <algorithm>
#include <cmath>
#include <numbers>

VoiceStyle voiceStyle(Voice voice) noexcept
{
    switch (voice) {
    case Voice::Pilot:
        return { .tempo = 0.96, .pitch = 0.80, .machine = true };
    case Voice::Player:
        return { .tempo = 1.04, .pitch = 0.87 };
    case Voice::Captive:
        return { .tempo = 0.98, .pitch = 1.17 };
    case Voice::Doctor:
        return { .tempo = 0.90, .pitch = 0.94 };
    case Voice::Guide:
        break;
    }
    return {};
}

std::optional<Voice> voiceFromName(std::string_view name) noexcept
{
    if (name == "guide") {
        return Voice::Guide;
    }
    if (name == "pilot") {
        return Voice::Pilot;
    }
    if (name == "player") {
        return Voice::Player;
    }
    if (name == "captive") {
        return Voice::Captive;
    }
    if (name == "doctor") {
        return Voice::Doctor;
    }
    return std::nullopt;
}

std::vector<short> shapeVoice(std::span<const float> samples, int playbackRate, const VoiceStyle& style)
{
    std::vector<float> sound(samples.begin(), samples.end());
    if (style.machine && playbackRate > 0) {
        constexpr double ringHz = 52.0;
        constexpr double lowCutHz = 220.0;
        constexpr double highCutHz = 3600.0;
        const auto turn = 2.0 * std::numbers::pi / playbackRate;
        const auto low = 1.0 - std::exp(-turn * lowCutHz);
        const auto high = 1.0 - std::exp(-turn * highCutHz);
        const auto delay = static_cast<std::size_t>(playbackRate * 0.011); // A short tube.
        double rumble = 0.0;
        double smooth = 0.0;
        for (std::size_t i = 0; i < sound.size(); ++i) {
            const auto ringing = samples[i] * (0.62 + 0.38 * std::sin(turn * ringHz * static_cast<double>(i)));
            rumble += low * (ringing - rumble);
            smooth += high * (ringing - rumble - smooth);
            const auto echo = i >= delay ? 0.42 * sound[i - delay] : 0.0;
            sound[i] = static_cast<float>(std::tanh(1.9 * smooth + echo));
        }
    }
    std::vector<short> result(sound.size());
    std::transform(sound.begin(), sound.end(), result.begin(), [](float sample) {
        return static_cast<short>(std::clamp(sample, -1.0f, 1.0f) * 32767.0f);
    });
    return result;
}
